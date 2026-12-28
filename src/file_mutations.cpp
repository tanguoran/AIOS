#include "file_store.hpp"
#include "file_home.hpp"
#include "text.hpp"

#include <algorithm>
#include <set>

namespace aios::files {
namespace {
bool alias_name(const string& name) {
    return name.size()>4 && name.size()<=28 && name.rfind("new_",0)==0 &&
           name.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_")==string::npos;
}

string add_version(sqlite3* db, const string& id, Number rev, const string& blob, Number size, Number time) {
    string version=token();
    if (!key(version) || !key(blob)) return "unavailable";
    Statement insert(db,"INSERT INTO versions(id,node,rev,blob,size,created) VALUES(?,?,?,?,?,?)");
    return insert.put(1,version).put(2,id).put(3,rev).put(4,blob).put(5,size).put(6,time).done()
        ? string{} : sql_error(db);
}

} // namespace

bool short_text(const string& text) {
    if (text.size()>8192) return false;
    std::string_view body(text);
    for (;;) {
        auto end=body.find_first_of("\r\n\t");
        if (!valid_text(body.substr(0,end))) return false;
        if (end==std::string_view::npos) return true;
        body.remove_prefix(end+1);
    }
}

namespace {
string previous(sqlite3* db, const Node& src, const string& version, string& blob, Number& size) {
    Statement q(db,version.empty() ?
                "SELECT blob,size FROM versions WHERE node=? AND rev=?" :
                "SELECT blob,size FROM versions WHERE node=? AND id=?");
    q.put(1,src.id);
    if (version.empty()) q.put(2,src.content); else q.put(2,version);
    if (q.step()!=SQLITE_ROW) return "version_missing";
    blob=q.text(0);
    size=q.num(1);
    return key(blob) && size>=0 && size<=max_bytes ? string{} : "corrupt";
}
} // namespace

// One collision policy for existing home entries and browser downloads.
string numbered_name(const string& original,int index) {
    const auto dot=original.find_last_of('.');
    const auto suffix=dot!=string::npos && dot>0 && original.size()-dot<=32
        ? original.substr(dot) : string{};
    const auto tail=" ("+std::to_string(index)+")"+suffix;
    auto n=std::min(original.size()-suffix.size(),255-tail.size());
    while (n && n<original.size() && (uint8_t(original[n])&0xc0)==0x80) --n;
    return original.substr(0,n)+tail;
}

bool FileStore::touch(const string& parent) {
    Statement s(db,"UPDATE nodes SET children=children+1 WHERE id=? AND dir=1 AND trashed=0");
    return s.put(1,parent).done() && sqlite3_changes(db)==1;
}

string FileStore::parent_check(const string& target, const string& moving) const {
    Node parent;
    Json path;
    if (!live(target,parent,nullptr,&path) || !parent.dir) return "parent_missing";
    if (home && home->blocked(target)) return "denied";
    if (path.size()>max_depth) return "depth_limit";
    if (moving.empty()) return {};
    for (auto& row : path) if (str(row,"node_ref")==moving) return "cycle";
    // Include the deepest descendant so a move cannot strand part of a tree.
    Statement depth(db,"WITH RECURSIVE tree(id,d) AS (VALUES(?,0) UNION ALL "
                       "SELECT n.id,t.d+1 FROM nodes n JOIN tree t ON n.parent=t.id WHERE t.d<=?)"
                       " SELECT max(d) FROM tree");
    if (depth.put(1,moving).put(2,max_depth).step()!=SQLITE_ROW) return sql_error(db);
    return Number(path.size())+depth.num(0)>max_depth ? "depth_limit" : string{};
}

// Preview and commit execute the same catalog mutations. Previews always
// roll back and never create a blob, a receipt or any public node handle.
string FileStore::change(const Json& a, Batch& batch, BlobWriter* writer, Json& result) {
    auto& aliases=batch.aliases;
    auto op=str(a,"op");
    auto id=str(a,"node_ref"), target=str(a,"parent_ref"), name=str(a,"name");
    auto at=now_ms();
    if (a.contains("name") && !valid_name(name)) return "invalid_name";
    if (a.contains("parent_ref") && !key(target)) {
        auto alias=aliases.find(target);
        if (alias==aliases.end()) return "invalid_parent";
        target=alias->second;
    }
    Node n;
    if (op!="mkdir" && op!="create_text") {
        if (!key(id) || id==root_id) return "invalid_target";
        if (op=="restore" || op=="purge") {
            if (!fetch(id,n) || !n.trashed) return "not_trashed";
        } else if (!live(id,n)) return "not_found";
        if (n.rev<=0 || n.content<0) return "corrupt";
    }
    string blob;
    Number size=0;
    auto snapshot=[&](const string& version,bool require_text=false) -> string {
        string existing, bytes;
        Number length=0;
        auto err=previous(db,n,version,existing,length);
        if (home && err=="version_missing" && version.empty() && batch.preview) {
            err=home->snapshot(n,true,require_text,existing,length);
            if (err.empty()) batch.simulated.insert(existing);
        }
        if (!err.empty()) return err;
        if (require_text && length>8192) return "stream_required";
        if (!batch.simulated.count(existing)) {
            // Verify the physical size and first checksummed block before
            // linking. Other blocks remain checked on each bounded read.
            err=read_checked(existing,length,0,require_text ? 8192 : 1,bytes);
            if (!err.empty()) return err;
            if (require_text && !short_text(bytes)) return "stream_required";
        }
        if (!require_text) {
            blob=existing;
            size=length;
        }
        return {};
    };
    if (op=="create_text" || op=="save_text") {
        if (!a.contains("text") || !a.at("text").is_string() || !short_text(str(a,"text")))
            return "invalid_text";
        if (!batch.preview && (!writer || !writer->published)) return "missing_bytes";
        blob=writer ? writer->blob : token();
        size=writer ? writer->total : Number(str(a,"text").size());
        if (batch.preview) batch.simulated.insert(blob);
    }
    if (op=="mkdir" || op=="create_text" || op=="copy") {
        if (op=="mkdir") {
            if (!fields(a,{"op","parent_ref","name","as"})) return "invalid";
            if (a.contains("as") && (!alias_name(str(a,"as")) || aliases.count(str(a,"as"))))
                return "invalid_alias";
        } else if (op=="create_text") {
            if (!fields(a,{"op","parent_ref","name","text"})) return "invalid";
        } else {
            if (!fields(a,{"op","parent_ref","node_ref","name"}) || n.dir) return "invalid_copy";
            if (name.empty()) name=n.name;
            auto err=snapshot({});
            if (!err.empty()) return err;
        }
        if (!valid_name(name)) return "invalid_name";
        auto err=parent_check(target,{});
        if (!err.empty()) return err;
        // Resolve concurrent saves inside the very same transaction as INSERT.
        // A request never authorizes replacing a file, even after a long transfer.
        if (writer && writer->keep_both && op=="create_text") {
            const auto original=name;
            string existing;
            for (int i=1;;++i) {
                bool used=child(target,name,existing);
                if (!used && home) {
                    auto error=home->occupied(target,name,used);
                    if (!error.empty()) return error;
                }
                if (!used) break;
                if (i>9999) return "name_conflict";
                name=numbered_name(original,i);
            }
            result["name"]=name;
        }
        id=token();
        if (!key(id)) return "unavailable";
        bool dir=op=="mkdir";
        Statement create(db,"INSERT INTO nodes(id,parent,name,dir,modified,content,size) VALUES(?,?,?,?,?,?,?)");
        if (!create.put(1,id).put(2,target).put(3,name).put(4,dir).put(5,at).put(6,dir?0:1).put(7,size).done())
            return sql_error(db);
        if (dir && a.contains("as")) aliases.emplace(str(a,"as"),id);
        if (!dir) {
            err=add_version(db,id,1,blob,size,at);
            if (!err.empty()) return err;
        }
        if (!touch(target)) return sql_error(db);
    } else if (op=="save_text" || op=="restore_version") {
        if (n.dir) return "not_file";
        if (number(a,"base_rev")!=n.content) return "stale_content";
        if (op=="save_text") {
            if (!fields(a,{"op","node_ref","text","base_rev"})) return "invalid";
            if (!batch.streaming) {
                auto err=snapshot({},true);
                if (!err.empty()) return err;
            }
        } else {
            auto version=str(a,"version_ref");
            if (!fields(a,{"op","node_ref","version_ref","base_rev"}) || !key(version)) return "invalid";
            auto err=snapshot(version);
            if (!err.empty()) return err;
        }
        auto err=add_version(db,id,n.content+1,blob,size,at);
        if (!err.empty()) return err;
        Statement save(db,"UPDATE nodes SET rev=rev+1,content=content+1,modified=?,size=? WHERE id=? AND content=?");
        if (!save.put(1,at).put(2,size).put(3,id).put(4,n.content).done() || sqlite3_changes(db)!=1 ||
            !touch(n.parent)) return sql_error(db);
    } else if (op=="rename" || op=="move" || op=="restore") {
        if (op=="rename") {
            if (!fields(a,{"op","node_ref","name"}) || name.empty()) return "invalid";
            target=n.parent;
        } else {
            if (!fields(a,{"op","node_ref","parent_ref","name"})) return "invalid";
            if (op=="restore" && target.empty()) target=n.original;
            if (name.empty()) name=n.name;
        }
        if (target==n.parent && name==n.name) return "unchanged";
        auto err=parent_check(target,n.dir ? id : string{});
        if (!err.empty()) return err;
        Statement update(db,"UPDATE nodes SET parent=?,name=?,rev=rev+1,edge=edge+?,modified=?,"
                            "trashed=0,original='' WHERE id=?");
        if (!update.put(1,target).put(2,name).put(3,n.parent!=target).put(4,at).put(5,id).done())
            return sql_error(db);
        if ((!n.parent.empty() && n.parent!=target && !touch(n.parent)) || !touch(target)) return sql_error(db);
    } else if (op=="tag" || op=="favorite") {
        if (op=="tag") {
            auto tag=str(a,"tag");
            if (!fields(a,{"op","node_ref","tag","present"}) || tag.empty() || tag.size()>40 ||
                !valid_text(tag) || !a.contains("present") || !a.at("present").is_boolean()) return "invalid_tag";
            Statement update(db,a.at("present").get<bool>() ?
                             "INSERT OR IGNORE INTO tags VALUES(?,?)" : "DELETE FROM tags WHERE node=? AND tag=?");
            if (!update.put(1,id).put(2,tag).done()) return sql_error(db);
            Statement count(db,"SELECT count(*) FROM tags WHERE node=?");
            if (count.put(1,id).step()!=SQLITE_ROW || count.num(0)>32) return "tag_limit";
        } else {
            if (!fields(a,{"op","node_ref","enabled"}) || !a.contains("enabled") ||
                !a.at("enabled").is_boolean()) return "invalid";
            n.favorite=a.at("enabled").get<bool>();
        }
        Statement meta(db,"UPDATE nodes SET rev=rev+1,favorite=? WHERE id=?");
        if (!meta.put(1,n.favorite).put(2,id).done() || !touch(n.parent)) return sql_error(db);
    } else if (op=="trash" || op=="purge") {
        if (!fields(a,{"op","node_ref"})) return "invalid";
        Statement count(db,"WITH RECURSIVE tree(id) AS (VALUES(?) UNION SELECT n.id FROM nodes n "
                           "JOIN tree t ON n.parent=t.id) SELECT count(*) FROM tree");
        if (count.put(1,id).step()!=SQLITE_ROW) return sql_error(db);
        result["affected"]=count.num(0);
        if (op=="purge") {
            if (home && n.dir) {
                auto err=home->check_purge(id);
                if (!err.empty()) return err;
            }
            Statement remove(db,"DELETE FROM nodes WHERE id=? AND trashed>0");
            if (!remove.put(1,id).done() || sqlite3_changes(db)!=1) return sql_error(db);
            result["purged"]=true;
            result["node_ref"]=id;
            return {};
        }
        Statement trash(db,"UPDATE nodes SET original=parent,parent=NULL,rev=rev+1,edge=edge+1,trashed=? WHERE id=?");
        if (!trash.put(1,at).put(2,id).done() || !touch(n.parent)) return sql_error(db);
    } else return "unknown_action";
    Node after;
    if (!fetch(id,after)) return "storage_io";
    result["node_ref"]=id;
    result["node_rev"]=after.rev;
    if (!after.dir) result["content_rev"]=after.content;
    return {};
}
} // namespace aios::files
