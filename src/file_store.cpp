#include "file_store.hpp"
#include "file_home.hpp"
#include "file_channel.hpp"
#include "text.hpp"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace aios::files {
namespace {
// One validated volume is bound to a single account. No public operation
// accepts a volume, an owner, a real path, a blob name or a SQL expression.
constexpr auto schema = R"SQL(
CREATE TABLE volume(
 singleton INTEGER PRIMARY KEY CHECK(singleton=1), uuid TEXT NOT NULL,
 owner INTEGER NOT NULL CHECK(owner=1000), root TEXT NOT NULL, seq INTEGER NOT NULL
) STRICT;
CREATE TABLE nodes(
 id TEXT PRIMARY KEY CHECK(length(id)=32), parent TEXT REFERENCES nodes(id) ON DELETE CASCADE,
 name TEXT NOT NULL, dir INTEGER NOT NULL CHECK(dir IN(0,1)),
 rev INTEGER NOT NULL DEFAULT 1, edge INTEGER NOT NULL DEFAULT 1,
 children INTEGER NOT NULL DEFAULT 1, content INTEGER NOT NULL DEFAULT 0,
 size INTEGER NOT NULL DEFAULT 0 CHECK(size>=0), modified INTEGER NOT NULL,
 trashed INTEGER NOT NULL DEFAULT 0, original TEXT NOT NULL DEFAULT '',
 favorite INTEGER NOT NULL DEFAULT 0, UNIQUE(parent,name)
) STRICT;
CREATE INDEX trash_time ON nodes(trashed);
CREATE TABLE versions(
 id TEXT PRIMARY KEY, node TEXT NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
 rev INTEGER NOT NULL, blob TEXT NOT NULL CHECK(length(blob)=32),
 size INTEGER NOT NULL CHECK(size>=0), created INTEGER NOT NULL, UNIQUE(node,rev)
) STRICT;
CREATE INDEX retained ON versions(blob);
CREATE TABLE tags(
 node TEXT NOT NULL REFERENCES nodes(id) ON DELETE CASCADE, tag TEXT NOT NULL,
 PRIMARY KEY(node,tag)
) STRICT;
CREATE TABLE operations(
 operation TEXT PRIMARY KEY, seq INTEGER NOT NULL UNIQUE, outcome TEXT NOT NULL
) STRICT;
PRAGMA user_version=1;
)SQL";

bool private_file(const char* name) {
    struct stat info{};
    return !lstat(name,&info) && S_ISREG(info.st_mode) && info.st_uid == geteuid() &&
           !(info.st_mode & 0077) && info.st_nlink == 1;
}

// Reject duplicate keys before interpreting a request. Bound nesting before
// constructing a JSON tree. Parsing in this target cannot throw exceptions.
Json parse(const string& wire) {
    int depth = 0;
    bool quoted = false, escape = false;
    for (char ch : wire) {
        if (escape) { escape = false; continue; }
        if (quoted && ch == '\\') { escape = true; continue; }
        if (ch == '"') quoted = !quoted;
        if (quoted) continue;
        if ((ch == '{' || ch == '[') && ++depth > 10) return nullptr;
        if ((ch == '}' || ch == ']') && --depth < 0) return nullptr;
    }
    if (depth || quoted) return nullptr;
    bool unique = true;
    std::vector<std::set<string>> seen;
    auto check = [&](int, Json::parse_event_t event, Json& value) {
        using Event = Json::parse_event_t;
        if (event == Event::object_start) seen.emplace_back();
        if (event == Event::object_end) seen.pop_back();
        if (event == Event::key && !seen.back().insert(value.get<string>()).second) unique = false;
        return true;
    };
    auto result = Json::parse(wire,check,false);
    return unique && result.is_object() ? result : Json(nullptr);
}
} // namespace

Number now_ms() {
    timespec t{};
    clock_gettime(CLOCK_REALTIME,&t);
    return t.tv_sec*1000LL + t.tv_nsec/1000000;
}
Number monotonic() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec;
}
bool key(const string& id) {
    return id.size()==32 && id.find_first_not_of("0123456789abcdef")==string::npos;
}
bool valid_name(const string& name) {
    return !name.empty() && name.size()<=255 && name!="." && name!=".." &&
           name.find_first_of("/\\")==string::npos && valid_text(name);
}
string str(const Json& j, const char* k) {
    auto it = j.find(k);
    return it!=j.end() && it->is_string() ? it->get<string>() : string{};
}
Number number(const Json& j, const char* k, Number fallback) {
    auto it = j.find(k);
    if (it==j.end()) return fallback;
    if (!it->is_number_integer()) return -1;
    if (it->is_number_unsigned() && it->get<uint64_t>()>9007199254740991ULL) return -1;
    auto v=it->get<Number>();
    return v<0 || v>9007199254740991LL ? -1 : v;
}
bool fields(const Json& j, std::initializer_list<const char*> allowed) {
    if (!j.is_object()) return false;
    for (auto it=j.begin(); it!=j.end(); ++it)
        if (std::find(allowed.begin(),allowed.end(),it.key())==allowed.end()) return false;
    return true;
}
Json fail(const string& code) { return {{"status","rejected"},{"error",code}}; }
Json ok() { return {{"status","ok"}}; }
string sql_error(sqlite3* db) {
    switch (sqlite3_errcode(db) & 255) {
        case SQLITE_FULL: return "no_space";
        case SQLITE_READONLY: return "read_only";
        case SQLITE_CORRUPT: case SQLITE_NOTADB: return "corrupt";
        case SQLITE_CONSTRAINT: return "name_conflict";
        default: return "storage_io";
    }
}

FileStore::FileStore(const string& volume, bool ro, int home_fd) : readonly(ro) {
    issue = initialize(volume);
    if (home_fd>=0) {
        home=std::make_unique<Home>(*this,home_fd);
        if (issue.empty()) {
            issue=home->attach();
            if (!issue.empty()) retry_home=monotonic()+5;
        }
    } else if (issue.empty()) {
        Statement bound(db,"SELECT 1 FROM sqlite_schema WHERE type='table' AND name='home_links'");
        if (home_fd!=-1 || bound.step()!=SQLITE_DONE) issue="home_unavailable";
    }
}
FileStore::~FileStore() {
    streams.clear();
    if (db) sqlite3_close(db);
    if (bytes_dir >= 0) close(bytes_dir);
}

string FileStore::seed(const string& volume) {
    Transaction tx(db);
    if (!tx.active || !run(db,schema)) return sql_error(db);
    root_id = token();
    Statement meta(db,"INSERT INTO volume VALUES(1,?,1000,?,1)");
    Statement root(db,"INSERT INTO nodes(id,name,dir,modified) VALUES(?,'我的文件',1,?)");
    if (!key(root_id) || !meta.put(1,volume).put(2,root_id).done() ||
        !root.put(1,root_id).put(2,now_ms()).done()) return sql_error(db);
    for (auto* name : {"文档","下载","图片","项目"}) {
        Statement item(db,"INSERT INTO nodes(id,parent,name,dir,modified) VALUES(?,?,?,1,?)");
        if (!item.put(1,token()).put(2,root_id).put(3,name).put(4,now_ms()).done()) return sql_error(db);
    }
    if (!tx.finish()) return sql_error(db);
    return {};
}

string FileStore::initialize(const string& volume) {
    bool fresh = false;
    if (private_file("fresh")) {
        char buf[34]{};
        int fd = open("fresh", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) return "wrong_volume";
        fresh = read(fd,buf,sizeof(buf)) == 33 && string(buf,33)==volume+"\n";
        close(fd);
        if (!fresh) return "wrong_volume";
    }
    struct stat info{};
    bool exists = !lstat("catalog.sqlite3",&info);
    if (exists && !private_file("catalog.sqlite3")) return "corrupt";
    if (!exists && (!fresh || readonly)) return "no_catalog";
    for (auto* name : {"catalog.sqlite3-journal","catalog.sqlite3-wal","catalog.sqlite3-shm"}) {
        if (!lstat(name,&info) && !private_file(name)) return "corrupt";
    }
    if (fresh && !readonly && mkdir("blobs",0700) && errno!=EEXIST) return file_error();
    bytes_dir = open("blobs",O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (bytes_dir<0 || fstat(bytes_dir,&info) || info.st_uid!=geteuid() || info.st_mode & 0077)
        return "corrupt";
    int flags = readonly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | (fresh ? SQLITE_OPEN_CREATE : 0);
    if (sqlite3_open_v2("/catalog.sqlite3",&db,flags | SQLITE_OPEN_NOFOLLOW,nullptr)!=SQLITE_OK)
        return "catalog_unavailable";
    sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 1024*1024);
    sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr);
    if (!run(db,"PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF; PRAGMA synchronous=EXTRA;"))
        return sql_error(db);
    Number version;
    {
        Statement query(db,"PRAGMA user_version");
        if (query.step()!=SQLITE_ROW) return sql_error(db);
        version = query.num(0);
    }
    if (!version && fresh && !readonly) {
        if (!run(db,"PRAGMA journal_mode=DELETE")) return sql_error(db);
        string err = seed(volume);
        if (!err.empty()) return err;
    } else if (version != 1) return "schema_mismatch";
    {
        Statement meta(db,"SELECT uuid,root FROM volume WHERE singleton=1 AND owner=1000 AND seq>0");
        if (meta.step()!=SQLITE_ROW || meta.text(0)!=volume) return "wrong_volume";
        root_id = meta.text(1);
        Node root;
        if (!fetch(root_id,root) || !root.dir || !root.parent.empty() || root.trashed) return "corrupt";
        Statement check(db,"PRAGMA quick_check(1)");
        if (check.step()!=SQLITE_ROW || check.text(0)!="ok") return "corrupt";
        Statement links(db,"PRAGMA foreign_key_check");
        if (links.step()!=SQLITE_DONE) return "corrupt";
        // Never collect storage using a catalog missing a live or trashed
        // file's current version, even if the SQLite pages themselves pass.
        Statement links_table(db,"SELECT 1 FROM sqlite_schema WHERE type='table' AND name='home_links'");
        const bool linked=links_table.step()==SQLITE_ROW;
        string check_heads="SELECT 1 FROM nodes n LEFT JOIN versions v "
                           "ON n.id=v.node AND n.content=v.rev WHERE n.dir=0 "
                           "AND (v.id IS NULL OR v.size!=n.size) ";
        // Native terminal entries have a live head, not a duplicated blob.
        if (linked) check_heads+="AND NOT EXISTS(SELECT 1 FROM home_links h WHERE h.id=n.id "
                                 "AND length(h.external)=32 AND length(h.stamp)>0 AND v.id IS NULL) ";
        Statement heads(db,(check_heads+"LIMIT 1").c_str());
        if (heads.step()!=SQLITE_DONE) return "corrupt";
    }
    if (readonly) return {};
    if (fresh) {
        int dir = open("/",O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        if (dir < 0) return file_error();
        bool sealed = !fsync(dir) && !unlink("fresh") && !fsync(dir);
        close(dir);
        if (!sealed) return file_error();
    }
    return collect() ? string{} : "cleanup_failed";
}

// Only service-generated unreferenced names are collectible. Never infer
// orphanhood from a failed SQL query or an unavailable/corrupt catalog.
bool FileStore::collect() {
    int fd = openat(bytes_dir, ".", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    DIR* directory = fdopendir(fd);
    if (!directory) { close(fd); return false; }
    bool clean = true, changed = false;
    for (;;) {
        errno = 0;
        auto* entry = readdir(directory);
        if (!entry) { if (errno) clean = false; break; }
        string name = entry->d_name;
        if (name == "." || name == "..") continue;
        if (name.rfind("tmp.",0)==0 && key(name.substr(4))) {
            bool active = false;
            for (auto& stream : streams)
                if (stream.second.writer && stream.second.writer->blob == name.substr(4)) active = true;
            if (active) continue;
        } else if (key(name)) {
            Statement used(db,"SELECT 1 FROM versions WHERE blob=? LIMIT 1");
            int result = used.put(1,name).step();
            if (result == SQLITE_ROW) continue;
            if (result != SQLITE_DONE) { clean = false; break; }
        } else continue;
        struct stat info{};
        if (fstatat(fd,name.c_str(),&info,AT_SYMLINK_NOFOLLOW) || !S_ISREG(info.st_mode) ||
            info.st_nlink != 1 || info.st_uid != geteuid() || unlinkat(fd,name.c_str(),0)) {
            clean = false;
            break;
        }
        damaged.erase(name);
        changed = true;
    }
    if (changed && fsync(fd)) clean = false;
    closedir(directory);
    return clean;
}

Number FileStore::sequence() const {
    Statement q(db,"SELECT seq FROM volume WHERE singleton=1");
    return q.step()==SQLITE_ROW ? q.num(0) : -1;
}

Json Node::describe() const {
    Json row = {{"node_ref",id},{"name",name},{"kind",dir?"folder":"file"},
                {"node_rev",rev},{"modified",modified},{"favorite",favorite}};
    if (!parent.empty()) row["parent_ref"] = parent;
    if (dir) row["children_rev"] = children;
    else { row["content_rev"] = content; row["bytes"] = size; }
    if (trashed) { row["trashed"]=trashed; row["original_parent_ref"]=original; }
    return row;
}

bool FileStore::fetch(const string& id, Node& node) const {
    if (!key(id)) return false;
    Statement q(db,"SELECT parent,name,dir,rev,edge,children,content,size,modified,trashed,original,favorite"
                   " FROM nodes WHERE id=?");
    if (q.put(1,id).step()!=SQLITE_ROW) return false;
    node = {id, q.text(0), q.text(1), q.text(10), q.num(2)!=0, q.num(11)!=0,
            q.num(3),q.num(4),q.num(5),q.num(6),q.num(7),q.num(8),q.num(9)};
    return valid_name(node.name) && node.size >= 0 && node.size <= max_bytes;
}

bool FileStore::live(const string& id, Node& node, string* lineage, Json* parents) const {
    if (!fetch(id,node)) return false;
    Node current = node;
    if (lineage) lineage->clear();
    if (parents) *parents = Json::array();
    for (int i=0; i<=max_depth; ++i) {
        if (current.trashed || (i && (!current.dir || (home && home->blocked(current.id))))) return false;
        if (lineage) *lineage += current.id + ":" + std::to_string(current.edge) + "/";
        if (parents) parents->push_back({{"node_ref",current.id},{"name",current.name}});
        if (current.id == root_id) {
            if (parents) std::reverse(parents->begin(),parents->end());
            return current.parent.empty();
        }
        auto parent = current.parent;
        if (!fetch(parent,current)) return false;
    }
    return false;
}

bool FileStore::child(const string& parent, const string& name, string& id) const {
    Statement q(db,"SELECT id FROM nodes WHERE parent=? AND name=?");
    if (q.put(1,parent).put(2,name).step()!=SQLITE_ROW) return false;
    id = q.text(0);
    return key(id);
}

void FileStore::expire() {
    const auto now = monotonic();
    auto clear = [now](auto& cache) {
        for (auto it=cache.begin(); it!=cache.end();) {
            if (it->second.expires <= now) it = cache.erase(it);
            else ++it;
        }
    };
    clear(plans);
    clear(pages);
    clear(streams);
}

Json FileStore::dispatch(const Json& request,int buffer) {
    const auto op = str(request,"op");
    if((buffer>=0)!=(op=="read.block"||op=="write.block"))return fail("invalid_buffer");
    if (home && op!="read.range" && op!="read.block" && op!="read.close" &&
        op!="write.chunk" && op!="write.block" && op!="write.abort" &&
        op!="operation.status" && op!="operation.cancel") {
        auto err=home->sync();
        if (!err.empty()) return fail(err);
    }
    if (op == "volume.status") {
        if (!fields(request,{"op"})) return fail("invalid");
        struct statvfs info{};
        auto seq=sequence();
        if (statvfs("/",&info) || seq<1) return fail("storage_io");
        return {{"status","ok"},{"state",readonly ? "read_only" : "ready"},
                {"free_bytes",info.f_bavail * info.f_frsize},{"total_bytes",info.f_blocks * info.f_frsize},
                {"seq",seq},{"schema",1},{"home",bool(home)}};
    }
    if (op=="root.get" || op=="node.stat" || op=="folder.resolve" || op=="folder.ancestors" ||
        op=="changes.resume") return query(request);
    if (op=="folder.list" || op=="query.search" || op=="version.list" || op=="trash.list")
        return page(request);
    if (op=="read.open" || op=="read.range" || op=="read.block" || op=="read.close") return transfer(request,buffer);
    if (op=="operation.status") return operations(request);
    if (readonly) return fail("read_only");
    if (op=="write.begin" || op=="write.chunk" || op=="write.block" || op=="write.commit" || op=="write.abort")
        return transfer(request,buffer);
    if (op=="change.plan" || op=="change.apply" || op=="operation.cancel" || op=="trash.purge")
        return operations(request);
    return fail("unknown_operation");
}

string FileStore::call(const string& request,int buffer) {
    expire();
    auto j = parse(request);
    Json result;
    if (retry_home && monotonic()>=retry_home && str(j,"op")=="volume.status" &&
        (issue=="no_space"||issue=="stale_target"||issue=="name_conflict"||issue=="denied")) {
        issue=home->attach();
        retry_home=issue.empty()?0:monotonic()+5;
    }
    if (!j.is_object() || str(j,"op").empty()) result = fail("invalid");
    else if (!issue.empty()) result = {{"status","offline"},{"error",issue}};
    else result = dispatch(j,buffer);
    auto encoded = result.dump(-1, ' ', true, Json::error_handler_t::replace);
    return encoded.size() <= packet_limit ? encoded : fail("reply_limit").dump();
}
} // namespace aios::files
