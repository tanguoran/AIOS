#include "file_home.hpp"
#include "file_channel.hpp"

#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>

namespace aios::files {
namespace {
bool flush_dir(){
    int dir=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(dir<0)return false;
    bool ok=!fsync(dir);
    close(dir);
    return ok;
}
bool write_all(int fd,const string& bytes){
    size_t offset=0;
    while(offset<bytes.size()){
        auto n=write(fd,bytes.data()+offset,bytes.size()-offset);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        offset+=n;
    }
    return true;
}
constexpr auto pending="home.pending";
constexpr auto working="home.next";
constexpr auto limit=16<<20;
} // namespace

Home::Home(FileStore& s,int fd):store(s),db(s.db),channel(fd){}
Home::~Home(){if(channel>=0)close(channel);}

string Home::call(Json q,Json& reply,int* fd){
    if(!send_packet(channel,++ticket,q.dump()))return "home_unavailable";
    Json rows=Json::array();
    for(;;){
        string wire;
        uint64_t got;
        if(!receive_packet(channel,got,wire,fd)||got!=ticket)return "home_unavailable";
        reply=Json::parse(wire,nullptr,false);
        if(!reply.is_object())return "home_unavailable";
        if(!reply.contains("part"))break;
        for(auto& row:reply["part"])rows.push_back(std::move(row));
    }
    if(!rows.empty()&&reply.contains("rows")){
        for(auto& row:reply["rows"])rows.push_back(std::move(row));
        reply["rows"]=std::move(rows);
    }
    return str(reply,"error");
}

string Home::path(const string& id) const {
    Node node;
    Json names;
    if(!store.live(id,node,nullptr,&names))return {};
    string result=".";
    for(size_t i=1;i<names.size();++i)result+="/"+str(names[i],"name");
    return result;
}
string Home::identity(const string& id,string* stamp,string* ext) const {
    Statement link(db,"SELECT identity,stamp,external FROM home_links WHERE id=?");
    if(link.put(1,id).step()!=SQLITE_ROW)return {};
    if(stamp)*stamp=link.text(1);
    if(ext)*ext=link.text(2);
    return link.text(0);
}
string Home::bind(const string& id,const Json& info,const string& external){
    auto ident=str(info,"identity");
    if(ident.empty())return "stale_target";
    Statement insert(db,"INSERT INTO home_links(id,identity,stamp,external) VALUES(?,?,?,?) "
                        "ON CONFLICT(id) DO UPDATE SET identity=excluded.identity,stamp=excluded.stamp,"
                        "external=excluded.external");
    return insert.put(1,id).put(2,ident).put(3,str(info,"stamp")).put(4,external).done()?string{}:sql_error(db);
}

// Each published move is reversible until the sqlite operation receipt (or
// the individual migration link) is durable. A control file is always either
// the old complete plan or the next complete plan, never a partial JSON tail.
void Home::begin(const string& operation){
    journal={{"operation",operation},{"steps",Json::array()}};
}
string Home::record(const Json& step){
    if(!journal.is_object()||!key(str(journal,"operation")))return "storage_io";
    journal["steps"].push_back(step);
    string bytes=journal.dump();
    if(bytes.size()>limit)return "batch_limit";
    int fd=open(working,O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0)return file_error();
    bool ok=write_all(fd,bytes)&&!fsync(fd);
    close(fd);
    if(!ok||rename(working,pending)||!flush_dir()){
        auto error=file_error();
        unlink(working);
        return error;
    }
    return {};
}

string Home::finish(bool committed){
    if(!journal.is_object())return {};
    auto& steps=journal["steps"];
    if(!steps.is_array())return "recovery_required";
    for(auto it=steps.rbegin();it!=steps.rend();++it){
        const auto& s=*it;
        Json info;
        if(s.contains("discard")){
            if(!committed&&s.value("commit",false))continue;
            auto err=call({{"op","discard"},{"at",str(s,"discard")},{"dir",s.value("dir",false)},
                           {"purge",s.value("purge",false)}},info);
            if(!err.empty())return err;
        }else if(!committed){
            auto from=str(s,"to"),back=str(s,"at"),expected=str(s,"expect");
            auto err=call({{"op","stat"},{"at",from}},info);
            if(!err.empty())return err;
            if(str(info,"identity")!=expected)continue; // never move a different entry
            err=call({{"op","move"},{"at",from},{"to",back},{"expect",expected}},info);
            if(!err.empty())return err;
        }
    }
    if(!steps.empty()&&((unlink(pending)&&errno!=ENOENT)||!flush_dir()))return "storage_io";
    journal=nullptr;
    return {};
}

string Home::recover(){
    if(!store.readonly&&unlink(working)&&errno!=ENOENT)return file_error();
    int fd=open(pending,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return errno==ENOENT?string{}:file_error();
    struct stat st{};
    bool valid=!store.readonly&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
               st.st_nlink==1&&st.st_size>0&&st.st_size<=limit;
    string data;
    if(valid){
        data.resize(st.st_size);
        valid=::read(fd,data.data(),data.size())==st.st_size;
    }
    close(fd);
    if(!valid)return "recovery_required";
    journal=Json::parse(data,nullptr,false);
    auto ref=str(journal,"operation");
    if(!key(ref)||!journal.contains("steps"))return "recovery_required";
    Statement done(db,journal.value("migration",false)?"SELECT 1 FROM home_links WHERE id=?":
                                                       "SELECT 1 FROM operations WHERE operation=?");
    int rc=done.put(1,ref).step();
    if(rc!=SQLITE_ROW&&rc!=SQLITE_DONE)return sql_error(db);
    return finish(rc==SQLITE_ROW);
}

string Home::move(const string& source,const string& target,const string& expected,
                  const string& parent,const string& stamp,Json& after){
    if(source.empty()||target.empty()||expected.empty())return "stale_target";
    Json op={{"op","move"},{"at",source},{"to",target},{"expect",expected},{"parent",parent},{"stamp",stamp}};
    auto error=record(op);
    return error.empty()?call(op,after):error;
}

string Home::publish(const Node& n,const string& target,Json& after){
    const auto slot=token();
    if(!key(slot))return "storage_io";
    string blob;
    if(!n.dir){
        Statement q(db,"SELECT blob FROM versions WHERE node=? AND rev=?");
        if(q.put(1,n.id).put(2,n.content).step()!=SQLITE_ROW)return "version_missing";
        blob=q.text(0);
        if(n.size+reserve_bytes>available())return "no_space";
    }
    string error=record({{"discard",slot},{"dir",n.dir}});
    if(!error.empty())return error;
    int fd=-1;
    Json stage;
    error=call({{"op","stage"},{"at",slot},{"dir",n.dir}},stage,&fd);
    if(!error.empty())return error;
    if(!n.dir){
        if(fd<0)return "storage_io";
        // Strip and verify the private block checksums. Never expose the
        // catalog blob itself, even for a zero-length file or a large .deb.
        for(Number offset=0;offset<n.size||!offset;offset+=block_limit){
            string bytes;
            error=store.read_checked(blob,n.size,offset,block_limit,bytes);
            if(!error.empty())break;
            if(!write_all(fd,bytes)){error=file_error();break;}
        }
        if(error.empty()&&fsync(fd))error=file_error();
        close(fd);
        if(!error.empty())return error;
    }
    return move(slot,target,str(stage,"identity"),identity(n.parent),{},after);
}

string Home::attach(){
    if(!store.readonly&&!run(db,"CREATE TABLE IF NOT EXISTS home_links("
        "id TEXT PRIMARY KEY REFERENCES nodes(id) ON DELETE CASCADE,"
        "identity TEXT NOT NULL UNIQUE,stamp TEXT NOT NULL,external TEXT NOT NULL) STRICT"))
        return sql_error(db);
    if(!run(db,"CREATE TEMP TABLE IF NOT EXISTS unreadable(id TEXT PRIMARY KEY)"))return sql_error(db);
    auto err=recover();
    if(!err.empty())return err;
    Json root;
    err=call({{"op","root"}},root);
    if(!err.empty())return err;
    auto known=identity(store.root_id);
    if(known.empty()){
        if(store.readonly)return "migration_required";
        err=migrate();
        if(!err.empty())return err;
        // The root link seals the import. Later rm, even of a default
        // directory, is a real deletion and must never re-run the import.
        err=bind(store.root_id,root);
        if(!err.empty())return err;
    }else if(known!=str(root,"identity"))return "home_changed";
    return sync();
}

string Home::migrate(){
    // Import parent first, retaining existing references, tags and revisions.
    // An existing directory is merged, never renamed or replaced. A file,
    // symlink or type conflict always reserves its spelling for the shell.
    std::vector<string> ids;
    {
        Statement pending_nodes(db,"WITH RECURSIVE tree(id,depth) AS (VALUES(?,0) UNION ALL SELECT n.id,t.depth+1 FROM "
            "nodes n JOIN tree t ON n.parent=t.id WHERE NOT n.trashed) SELECT id FROM tree WHERE id<>? "
            "AND NOT EXISTS(SELECT 1 FROM home_links h WHERE h.id=tree.id) ORDER BY depth,id");
        pending_nodes.put(1,store.root_id).put(2,store.root_id);
        int step;
        while((step=pending_nodes.step())==SQLITE_ROW)ids.push_back(pending_nodes.text(0));
        if(step!=SQLITE_DONE)return sql_error(db);
    }
    for(const string& id:ids){
        Node n;
        if(!store.live(id,n))return "corrupt";
        string parent=path(n.parent),original=n.name,target;
        if(parent.empty())return "stale_target";
        Json info;
        for(int i=0;;++i){
            if(i>9999)return "name_conflict";
            if(i){
                n.name=numbered_name(original,i);
                string occupied;
                if(store.child(n.parent,n.name,occupied))continue;
            }
            target=parent+"/"+n.name;
            auto err=call({{"op","stat"},{"at",target}},info);
            if(!err.empty())return err;
            if(info.value("absent",false)||(!i&&n.dir&&info.value("dir",false)))break;
        }
        begin(id);
        journal["migration"]=true;
        auto import=[&]()->string{
            Transaction tx(db);
            if(!tx.active)return sql_error(db);
            if(n.name!=original){
                Statement rename(db,"UPDATE nodes SET name=?,rev=rev+1 WHERE id=?");
                if(!rename.put(1,n.name).put(2,id).done()||!store.touch(n.parent)||
                   !run(db,"UPDATE volume SET seq=seq+1"))return sql_error(db);
            }
            if(info.value("absent",false)){
                auto err=publish(n,target,info);
                if(!err.empty())return err;
            }
            auto err=bind(id,info);
            if(!err.empty())return err;
            return tx.finish()?string{}:sql_error(db);
        };
        auto err=import();
        auto cleanup=finish(err.empty());
        if(!err.empty())return err;
        if(!cleanup.empty())return cleanup;
    }
    return {};
}

// The POSIX tree is authoritative, including edits made with no Files card
// open. Match by inode+birth time, never by displayed text or a stale path.
// Reading metadata does not snapshot dotfiles, caches, or shell history.
string Home::reconcile(const Json& snapshot){
    const auto& rows=snapshot.at("rows");
    const bool shallow=snapshot.contains("parents");
    std::map<string,string> folders{{"",store.root_id}};
    std::set<string> denied;
    std::vector<string> selected;
    struct Old {string id,parent,name,stamp,external;bool seen=false;};
    struct Delta {const Json* row;string id,parent;Old* old;};
    std::map<string,Old> linked;
    {
        string query="SELECT h.identity,n.id,n.parent,n.name,h.stamp,h.external FROM nodes n "
                     "JOIN home_links h ON h.id=n.id WHERE ";
        if(shallow){
            query+="n.parent IN (";
            for(const auto& p:snapshot.at("parents")){
                auto id=p.get<string>();
                if(!id.empty()){
                    Statement lookup(db,"SELECT id FROM home_links WHERE identity=?");
                    if(lookup.put(1,id).step()!=SQLITE_ROW)return "stale_target";
                    folders.emplace(id,lookup.text(0));
                }
                query+=selected.empty()?"?":",?";
                selected.push_back(folders.at(id));
            }
            query+=")";
        }else{
            query+="n.id IN (WITH RECURSIVE visible(id) AS (VALUES(?) UNION ALL SELECT e.id FROM nodes e"
                   " JOIN visible v ON e.parent=v.id WHERE NOT e.trashed) SELECT id FROM visible WHERE id<>?)";
            selected={store.root_id,store.root_id};
        }
        Statement live(db,query.c_str());
        int index=1;
        for(const auto& id:selected)live.put(index++,id);
        int step;
        while((step=live.step())==SQLITE_ROW)
            linked.emplace(live.text(0),Old{live.text(1),live.text(2),live.text(3),live.text(4),live.text(5)});
        if(step!=SQLITE_DONE)return sql_error(db);
    }
    std::vector<Delta> changes;
    std::set<string> parents,removed;
    for(auto& item:rows){
        auto name=str(item,"name"),id=str(item,"identity");
        auto p=folders.find(str(item,"parent"));
        if(id.empty()||!valid_name(name)||p==folders.end())return "stale_target";
        auto it=linked.find(id);
        auto* old=it==linked.end()?nullptr:&it->second;
        string ref=old?old->id:token();
        if(!key(ref)||(old&&old->seen))return "stale_target";
        if(item.value("dir",false)){
            if(shallow&&(!old||old->parent!=p->second||old->name!=name))return "stale_target";
            if(item.value("opaque",false))denied.insert(ref);
            folders.emplace(id,ref);
        }
        if(old){
            old->seen=true;
            if(old->parent==p->second&&old->name==name&&old->stamp==str(item,"stamp"))continue;
            parents.insert(old->parent);
        }
        parents.insert(p->second);
        changes.push_back({&item,ref,p->second,old});
    }
    // A chmod that denies directory enumeration must never be mistaken for
    // rm -r. Keep the subtree and its references, but exclude descendants
    // from queries and forbid reads until the terminal can list it again.
    bool permissions=!shallow&&denied!=unreadable;
    if(permissions){
        if(!run(db,"DELETE FROM temp.unreadable"))return sql_error(db);
        for(auto& id:denied){
            Statement add(db,"INSERT INTO temp.unreadable VALUES(?)");
            if(!add.put(1,id).done())return sql_error(db);
        }
        unreadable=denied;
    }
    if(!shallow&&!denied.empty()){
        Statement keep(db,"WITH RECURSIVE locked(id) AS (SELECT id FROM temp.unreadable UNION ALL "
            "SELECT n.id FROM nodes n JOIN locked t ON t.id=n.parent)"
            " SELECT identity FROM home_links WHERE id IN (SELECT id FROM locked)");
        int step;
        while((step=keep.step())==SQLITE_ROW){
            auto pos=linked.find(keep.text(0));
            if(pos!=linked.end())pos->second.seen=true;
        }
        if(step!=SQLITE_DONE)return sql_error(db);
    }
    for(auto& entry:linked)if(!entry.second.seen){
        removed.insert(entry.second.id);
        parents.insert(entry.second.parent);
    }
    if(changes.empty()&&removed.empty()&&(!permissions||store.readonly))return {};
    if(store.readonly)return "recovery_required";
    Transaction tx(db);
    if(!tx.active)return sql_error(db);
    // Detach all moving edges first. Handles name swaps and moving a file
    // out of a directory just before the shell removes that directory.
    for(auto& c:changes)if(c.old){
        Statement detach(db,"UPDATE nodes SET parent=NULL WHERE id=?");
        if(!detach.put(1,c.id).done())return sql_error(db);
    }
    for(const auto& id:removed){
        Statement drop(db,"DELETE FROM nodes WHERE id=?");
        if(!drop.put(1,id).done())return sql_error(db);
    }
    for(auto& c:changes){
        auto& row=*c.row;
        auto name=str(row,"name");
        auto dir=row.value("dir",false);
        Number size=number(row,"size"),modified=number(row,"modified",0);
        if(size<0||size>max_bytes)return "stale_target";
        bool bytes=!dir&&(!c.old||c.old->stamp!=str(row,"stamp"));
        if(!c.old){
            Statement create(db,"INSERT INTO nodes(id,parent,name,dir,content,size,modified) VALUES(?,?,?,?,?,?,?)");
            if(!create.put(1,c.id).put(2,c.parent).put(3,name).put(4,dir).put(5,!dir).put(6,size)
                      .put(7,modified).done())return sql_error(db);
        }else{
            Statement update(db,"UPDATE nodes SET parent=?,name=?,rev=rev+1,edge=edge+?,"
                                "content=content+?,size=?,modified=? WHERE id=?");
            if(!update.put(1,c.parent).put(2,name).put(3,c.parent!=c.old->parent).put(4,bytes)
                      .put(5,size).put(6,modified).put(7,c.id).done())return sql_error(db);
        }
        auto external=bytes?token():c.old?c.old->external:string{};
        if(bytes&&!key(external))return "storage_io";
        auto err=bind(c.id,row,external);
        if(!err.empty())return err;
    }
    for(auto& id:parents)if(!removed.count(id)&&!store.touch(id))return sql_error(db);
    if(!run(db,"UPDATE volume SET seq=seq+1")||!tx.finish())return sql_error(db);
    // A shell unlink has no trash semantics. Keep only versions still
    // referenced by other files or explicit File Service trash entries.
    if(!removed.empty()&&!store.collect())return "cleanup_failed";
    return {};
}

string Home::sync(){
    if(journal.is_object()){
        auto error=recover();
        if(!error.empty())return error;
        journal=nullptr;
        dirty=true;
    }
    for(int i=0;i<3;++i){
        Json reply;
        auto err=call({{"op","scan"},{"force",dirty}},reply);
        if(err.empty()&&reply.value("unchanged",false))return {};
        dirty=true;
        if(err.empty()){
            if(!reply.contains("rows")||!reply["rows"].is_array())return "home_unavailable";
            err=reconcile(reply);
        }
        if(err=="stale_target"||err=="name_conflict")continue;
        if(err.empty())dirty=false;
        return err;
    }
    return "stale_target";
}

// Names occupied by unlisted special entries also count for keep_both.
string Home::occupied(const string& folder,const string& name,bool& used){
    auto base=path(folder);
    if(base.empty())return "stale_target";
    Json info;
    auto error=call({{"op","stat"},{"at",base+"/"+name}},info);
    if(error.empty())used=!info.value("absent",false);
    return error;
}

string Home::check_purge(const string& id){
    Json reply;
    return call({{"op","check_purge"},{"at",id}},reply);
}

string Home::read(const Node& n,const string& version,FileStore::Stream& stream){
    string stamp,ref;
    auto id=identity(n.id,&stamp,&ref);
    if(!key(ref)||(!version.empty()&&version!=ref))return "not_found";
    int fd=-1;
    Json info;
    auto err=call({{"op","open"},{"at",path(n.id)},{"expect",id},{"stamp",stamp}},info,&fd);
    if(!err.empty())return err;
    if(fd<0)return "storage_io";
    stream.native.reset(new int(fd),[](int* p){close(*p);delete p;});
    stream.stamp=stamp;
    stream.size=n.size;
    stream.version=ref;
    return {};
}

// Materialize a native revision only when Files actually needs an immutable
// version (copy or edit). Merely viewing a directory or previewing a plan
// must not duplicate the user's home on the volume.
string Home::snapshot(const Node& n,bool preview,bool text,string& blob,Number& length){
    FileStore::Stream s;
    auto err=read(n,{},s);
    if(!err.empty())return err;
    length=n.size;
    if(text&&length>8192)return "stream_required";
    if(preview){
        blob=token();
        if(!key(blob))return "storage_io";
        if(!text)return {};
        string bytes;
        err=native_read(*s.native,s.stamp,length,0,8192,bytes);
        if(!err.empty())return err;
        return short_text(bytes)?string{}:"stream_required";
    }
    BlobWriter writer(store.bytes_dir,n.size);
    if(writer.fd<0)return file_error();
    for(Number at=0;at<n.size||!at;at+=block_limit){
        string bytes;
        err=native_read(*s.native,s.stamp,n.size,at,block_limit,bytes);
        if(!err.empty())return err;
        err=writer.append(bytes);
        if(!err.empty())return err;
    }
    err=writer.publish();
    if(!err.empty())return err;
    blob=writer.blob;
    Statement insert(db,"INSERT INTO versions(id,node,rev,blob,size,created) VALUES(?,?,?,?,?,?)");
    Statement mark(db,"UPDATE home_links SET external='' WHERE id=?");
    if(!insert.put(1,s.version).put(2,n.id).put(3,n.content).put(4,blob).put(5,n.size).put(6,n.modified).done()
        ||!mark.put(1,n.id).done())return sql_error(db);
    return {};
}

string Home::before(const Json& a,Node& old,string& location){
    auto op=str(a,"op");
    if(op=="mkdir"||op=="create_text"||op=="favorite"||op=="tag")return {};
    if(!store.fetch(str(a,"node_ref"),old))return "stale_target";
    location=old.trashed?old.id:path(old.id);
    if(location.empty())return "stale_target";
    if(op=="save_text"||op=="restore_version"||op=="copy"){
        string ext,blob;
        identity(old.id,nullptr,&ext);
        Number size;
        if(!ext.empty())return snapshot(old,false,false,blob,size);
    }
    return {};
}

string Home::after(const Json& a,const Node& old,const string& location,const Json& result){
    auto op=str(a,"op");
    if(op=="tag"||op=="favorite")return {};
    if(op=="purge")return record({{"discard",old.id},{"commit",true},{"purge",true}});
    Node n;
    if(!store.fetch(str(result,"node_ref"),n))return "stale_target";
    string target=n.trashed?n.id:path(n.id),stamp,external;
    if(target.empty())return "stale_target";
    auto id=identity(n.id,&stamp,&external);
    Json info;
    string error;
    if(op=="restore"&&id.empty()){
        // Catalog-only trash predating the upgrade has no physical subtree.
        std::vector<string> restore{n.id};
        for(size_t i=0;i<restore.size();++i){
            Node item;
            if(!store.fetch(restore[i],item))return "storage_io";
            error=publish(item,path(item.id),info);
            if(error.empty())error=bind(item.id,info);
            if(!error.empty())return error;
            if(item.dir){
                Statement list(db,"SELECT id FROM nodes WHERE parent=?");
                list.put(1,item.id);
                int rc;
                while((rc=list.step())==SQLITE_ROW)restore.push_back(list.text(0));
                if(rc!=SQLITE_DONE)return sql_error(db);
            }
        }
        return {};
    }
    if(op=="rename"||op=="move"||op=="restore"||op=="trash"){
        error=move(location,target,id,n.trashed?string{}:identity(n.parent),stamp,info);
    }else{
        if(op=="save_text"||op=="restore_version"){
            auto backup=token();
            if(!key(backup))return "storage_io";
            error=record({{"discard",backup},{"commit",true}});
            if(error.empty())error=move(location,backup,id,{},stamp,info);
            if(!error.empty())return error;
        }
        error=publish(n,target,info);
        external.clear();
    }
    return error.empty()?bind(n.id,info,external):error;
}
} // namespace aios::files
