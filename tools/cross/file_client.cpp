// Temporary in-guest client. Never linked into the desktop or service.
// Exercises only synthetic data through the normal authenticated Core socket.
#include "canvas_core.hpp"
#include "file_blocks.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <grp.h>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

using J=nlohmann::json;
using std::string;
using N=int64_t;
static canvas::CoreClient core;

[[noreturn]] static void error(int line) {
    std::printf("FILES TEST FAILED line=%d\n",line);
    std::fflush(stdout);
    _exit(1);
}
#define CHECK(expr) do { if (!(expr)) error(__LINE__); } while (false)

static J call(const J& args, const char* expected="ok", int line=0,int fd=-1) {
    auto response=J::parse(core.files(args.dump(-1,' ',true),fd),nullptr,false);
    if (!response.is_object() || (response.value("status","")!=expected && response.value("error","")!=expected)) {
        std::printf("FILES unexpected op=%s wanted=%s status=%s error=%s\n",
            args.value("op","").c_str(),expected,response.is_object()?response.value("status","").c_str():"invalid",
            response.is_object()?response.value("error","").c_str():"invalid");
        error(line);
    }
    return response;
}

static J plan(std::initializer_list<J> actions, const char* status="planned") {
    J batch=J::array();
    for (const auto& action:actions) batch.push_back(action);
    return call({{"op","change.plan"},{"actions",batch}},status,__LINE__);
}
static J apply_plan(const J& p, const char* status="committed", bool confirm=true) {
    J a={{"op","change.apply"},{"plan_ref",p.at("plan_ref")}};
    if (confirm && p.contains("confirmation_ref")) a["confirmation_ref"]=p.at("confirmation_ref");
    return call(a,status,__LINE__);
}
static J edit(J action) {
    auto p=plan({action});
    auto result=apply_plan(p);
    CHECK(result.at("items").size()==1);
    CHECK(call({{"op","operation.status"},{"operation_ref",p.at("operation_ref")}},"committed")==result);
    apply_plan(p,"stale_plan");
    return result.at("items").at(0);
}
static string root_id() {
    auto n=call({{"op","root.get"}}).at("node");
    CHECK(n.at("name")=="我的文件" && n.at("kind")=="folder");
    return n.at("node_ref");
}
static string folder(const string& root, std::initializer_list<string> segments) {
    return call({{"op","folder.resolve"},{"folder_ref",root},{"segments",segments}}).at("node").at("node_ref");
}
static J listing(const string& dir) {
    return call({{"op","folder.list"},{"folder_ref",dir}}).at("items");
}
static J find(const string& dir, const string& name) {
    for (const auto& n : listing(dir)) if (n.at("name")==name) return n;
    return nullptr;
}
static J create(const string& parent, const string& name, const string& text) {
    return {{"op","create_text"},{"name",name},{"parent_ref",parent},{"text",text}};
}
static J mkdir_in(const string& parent, const string& name) {
    return {{"op","mkdir"},{"parent_ref",parent},{"name",name}};
}
static J stat_node(const string& node) {
    return call({{"op","node.stat"},{"node_ref",node}}).at("node");
}
static string encoded(const string& bytes) {
    const char* h="0123456789abcdef";
    string result;
    for (unsigned char c : bytes) { result+=h[c >> 4]; result+=h[c & 15]; }
    return result;
}
static string read_range(const string& ref,N offset,N length=16384) {
    return call({{"op","read.range"},{"stream_ref",ref},{"offset",offset},{"length",length}}).at("hex");
}
static string read_all(const string& node,string version={}) {
    J args={{"op","read.open"},{"node_ref",node}};
    if (!version.empty()) args["version_ref"]=version;
    auto s=call(args);
    N total=s.at("bytes");
    string ref=s.at("stream_ref"),data;
    for (N i=0;i<total;i+=16384) data+=read_range(ref,i);
    CHECK(data.size()==size_t(total*2));
    CHECK(read_range(ref,total).empty());
    call({{"op","read.close"},{"stream_ref",ref}});
    return data;
}

static string pattern() {
    string data;
    for (unsigned i=0;i<131109;++i) data+=char((i*13+i/43)%256);
    return data;
}
static void stream_write(const J& s,const string& data) {
    string ref=s.at("stream_ref");
    for (size_t i=0;i<data.size();) {
        auto chunk=data.substr(i,13717);
        auto result=call({{"op","write.chunk"},{"stream_ref",ref},{"offset",i},{"hex",encoded(chunk)}});
        i+=chunk.size();
        CHECK(result.at("received")==i);
    }
}

static void create_tree(const string& root) {
    CHECK(listing(root).size()==4);
    const string projects=folder(root,{"项目"});
    auto camera=mkdir_in(projects,"相机固件");
    camera["as"]="new_cam";
    auto review=mkdir_in("new_cam","评审");
    review["as"]="new_review";
    auto old=mkdir_in("new_review","历史");
    old["as"]="new_old";
    auto prepared=plan({camera,review,old,create("new_review","标定记录.md","第一版\n合成正文"),
                        create("new_old","标定记录.md","原稿"),create("new_review","仕様.txt","東京 · test")});
    CHECK(listing(projects).empty());
    CHECK(prepared.at("count")==6);
    call({{"op","operation.status"},{"operation_ref",prepared.at("operation_ref")}},"pending");
    auto committed=apply_plan(prepared);
    CHECK(committed.at("items").size()==6);
    CHECK(committed==call({{"op","operation.status"},{"operation_ref",prepared.at("operation_ref")}},"committed"));
    const string dir=folder(root,{"项目","相机固件","评审"});
    CHECK(dir==committed.at("items").at(1).at("node_ref"));
    auto names=call({{"op","folder.ancestors"},{"node_ref",dir}}).at("path");
    CHECK(names.size()==4 && names[0]["name"]=="我的文件" && names[3]["name"]=="评审");
    J q={{"op","query.search"},{"folder_ref",dir},{"scope","subtree"},
         {"limit",1},{"filter",{{"extensions",{"MD"}},{"kind","file"}}}};
    auto first=call(q);
    CHECK(first.at("items").size()==1 && first.at("more"));
    q["cursor"]=first.at("cursor");
    auto second=call(q);
    CHECK(second.at("items").size()==1 && !second.at("more"));
    CHECK(first.at("items")[0]["parent_ref"]!=second.at("items")[0]["parent_ref"]);
    q["scope"]="here";
    call(q,"stale_cursor");
    q["scope"]="subtree";
    auto file=find(dir,"标定记录.md");
    string id=file.at("node_ref");
    CHECK(read_all(id)==encoded("第一版\n合成正文"));
    edit({{"op","tag"},{"node_ref",id},{"tag","测试"},{"present",true}});
    edit({{"op","favorite"},{"node_ref",id},{"enabled",true}});
    call(q,"stale_cursor");
    CHECK(call({{"op","query.search"},{"folder_ref",root},{"scope","subtree"},
                {"filter",{{"favorite",true},{"tags",{"测试"}},{"name","标定"}}}}).at("items").size()==1);
    CHECK(stat_node(id).at("content_rev")==1);
    std::puts("FILES hierarchy UTF8 query pages stale-cursor tag favorite receipts OK");

    auto proof=plan({create(dir,"收据",prepared.at("operation_ref").get<string>())});
    apply_plan(proof);
    auto stale=plan({mkdir_in(dir,"不能出现")});
    auto seq=call({{"op","volume.status"}}).at("seq");
    auto fresh=plan({mkdir_in(dir,"可见")});
    apply_plan(fresh);
    apply_plan(stale,"stale_plan");
    CHECK(find(dir,"不能出现").is_null());
    CHECK(call({{"op","changes.resume"},{"since",seq}}).at("refresh")==true);
    auto cycle=J{{"op","move"},{"node_ref",folder(root,{"项目","相机固件"})},{"parent_ref",dir}};
    plan({cycle},"cycle");
    plan({mkdir_in(dir,"会回滚"),mkdir_in(dir,"可见")},"name_conflict");
    CHECK(find(dir,"会回滚").is_null());
    auto cancel=plan({mkdir_in(dir,"不提交")});
    call({{"op","operation.cancel"},{"operation_ref",cancel.at("operation_ref")}},"cancelled");
    apply_plan(cancel,"stale_plan");
    plan({J{{"op","trash"},{"node_ref",root}}},"invalid_target");
    for (string name : {"",".","..","a/b","a\\b","a\nb","x\u202ey"}) plan({mkdir_in(dir,name)},"invalid_name");
    plan({mkdir_in(dir,string(256,'x'))},"invalid_name");
    call({{"op","root.get"},{"uid",1000}},"invalid");
    call({{"op","node.stat"},{"node_ref","/data/objects"}},"not_found");
    call({{"op","folder.resolve"},{"folder_ref",dir},{"segments",{".."}}},"invalid_name");
    call({{"op","folder.list"},{"folder_ref",dir},{"limit",UINT64_MAX}},"invalid_limit");
    call({{"op","changes.resume"},{"since",UINT64_MAX}},"invalid");
    call({{"op","change.plan"},{"actions",J::array()}},"invalid_batch");
    call({{"op","write.begin"},{"parent_ref",dir},{"name","超限"},{"bytes",UINT64_MAX}},"invalid_length");
    plan({create(dir,"无效正文",string("a\0b",3))},"invalid_text");
    plan({J{{"op","purge"},{"node_ref",id}}},"unknown_action");
    CHECK(J::parse(core.files(R"({"op":"root.get","op":"volume.status"})")).at("error")=="invalid");
    std::puts("FILES atomic rollback stale-plan cancel no-traversal duplicate-fields OK");
}

static string review(const string& root) {
    return folder(root,{"项目","相机固件","评审"});
}
static void paging(const string& root) {
    const string dir=edit(mkdir_in(root,"多页目录")).at("node_ref");
    for (int i=0;i<3;++i) {
        J actions=J::array();
        for (int j=0;j<32;++j) {
            int k=i*32+j;
            auto name=string("样本_%")+std::to_string(k)+(k%2 ? ".Md" : ".txt");
            actions.push_back(create(dir,name,string(k,'A')));
        }
        auto p=call({{"op","change.plan"},{"actions",actions}},"planned");
        CHECK(apply_plan(p).at("items").size()==32);
        actions.push_back(mkdir_in(dir,"越界"));
        call({{"op","change.plan"},{"actions",actions}},"invalid_batch");
    }
    edit(create(dir,".md","hidden"));
    edit(create(dir,"样本X1.md","ignored"));
    J q={{"op","query.search"},{"folder_ref",dir},{"scope","here"},{"limit",7},
         {"sort","size"},{"order","desc"},
         {"filter",{{"extensions",{"md","pdf"}},{"name","_%"},
                    {"bytes_min",4},{"bytes_max",90},{"modified_from",1},{"favorite",false}}}};
    int expected=89;
    std::set<string> seen;
    for (int i=0;;++i) {
        CHECK(i<8);
        auto page=call(q);
        for (auto& node : page.at("items")) {
            CHECK(node["bytes"]==expected && seen.insert(node.at("node_ref").get<string>()).second);
            expected-=2;
        }
        if (!page.at("more")) break;
        q["cursor"]=page["cursor"];
    }
    CHECK(seen.size()==43 && expected==3);
    q.erase("cursor");
    q["limit"]=50;
    q["filter"]={{"extensions",{"Md"}}};
    CHECK(call(q).at("items").size()==49);
    q["filter"]={{"name","' OR 1=1 --"}};
    CHECK(call(q).at("items").empty());
    q["filter"]={{"bytes_max","90"}};
    call(q,"invalid_filter");
    q["filter"]={{"bytes_min",3},{"bytes_max",2}};
    call(q,"invalid_filter");
    q["filter"]={{"name","样本"}};
    q["sort"]="unexpected";
    call(q,"invalid_sort");
    std::puts("FILES 98 entries, mixed filters, literal text, 7 pages, stable order OK");
}
static J save(const string& node,N rev,const string& text) {
    return {{"op","save_text"},{"node_ref",node},{"base_rev",rev},{"text",text}};
}
static J begin(const string& node,N rev,N size) {
    return call({{"op","write.begin"},{"node_ref",node},{"base_rev",rev},{"bytes",size}});
}
static J finish(const J& s,const char* status="committed") {
    return call({{"op","write.commit"},{"stream_ref",s.at("stream_ref")}},status);
}
static J guarded(const J& p) {
    CHECK(p.at("requires_confirmation")==true);
    apply_plan(p,"awaiting_confirmation",false);
    call({{"op","change.apply"},{"plan_ref",p.at("plan_ref")},{"confirmed",true}},"invalid");
    call({{"op","change.apply"},{"plan_ref",p.at("plan_ref")},{"confirmation_ref","no"}},"awaiting_confirmation");
    return apply_plan(p);
}
static void streams(const string& root) {
    const string dir=review(root), id=find(dir,"标定记录.md").at("node_ref");
    const string data=pattern();
    auto before=call({{"op","read.open"},{"node_ref",id}});
    auto writer=begin(id,1,data.size());
    finish(writer,"incomplete");
    call({{"op","write.chunk"},{"stream_ref",writer["stream_ref"]},{"offset",1},{"hex","01"}},"invalid_offset");
    call({{"op","write.chunk"},{"stream_ref",writer["stream_ref"]},{"offset",0},{"hex","z0"}},"invalid_chunk");
    stream_write(writer,data);
    CHECK(read_all(id)==encoded("第一版\n合成正文"));
    edit({{"op","rename"},{"node_ref",id},{"name","测量.md"}});
    CHECK(find(dir,"测量.md")["node_ref"]==id);
    CHECK(finish(writer)["items"][0]["content_rev"]==2);
    finish(writer,"invalid_stream");
    CHECK(read_range(before["stream_ref"],0)==encoded("第一版\n合成正文"));
    call({{"op","read.close"},{"stream_ref",before["stream_ref"]}});
    auto current=call({{"op","read.open"},{"node_ref",id}});
    CHECK(read_range(current["stream_ref"],65535,16384)==encoded(data.substr(65535,16384)));
    call({{"op","read.range"},{"stream_ref",current["stream_ref"]},{"offset",0},{"length",16385}},"invalid_range");
    call({{"op","read.close"},{"stream_ref",current["stream_ref"]}});
    auto versions=call({{"op","version.list"},{"node_ref",id}})["items"];
    CHECK(versions.size()==2 && versions[1]["content_rev"]==1);
    CHECK(read_all(id,versions[1]["version_ref"])==encoded("第一版\n合成正文"));
    auto copy=edit({{"op","copy"},{"node_ref",id},{"parent_ref",dir},{"name","数据.bin"}});
    CHECK(copy.at("node_ref")!=id && read_all(copy.at("node_ref"))==encoded(data));
    plan({save(copy.at("node_ref"),1,"truncate")},"stream_required");
    auto restore=plan({J{{"op","restore_version"},{"node_ref",id},{"base_rev",2},
                         {"version_ref",versions[1]["version_ref"]}}});
    CHECK(guarded(restore)["items"][0]["content_rev"]==3);
    CHECK(read_all(id)==encoded("第一版\n合成正文"));
    auto racing=begin(id,3,3);
    stream_write(racing,"old");
    CHECK(edit(save(id,3,"更新后"))["content_rev"]==4);
    finish(racing,"stale_content");
    CHECK(plan({save(id,3,"不可覆盖")},"stale_content")["current_rev"]==4);
    CHECK(read_all(id)==encoded("更新后") && stat_node(id)["content_rev"]==4);
    auto reader=call({{"op","read.open"},{"node_ref",id}});
    string old=folder(dir,{"历史"});
    edit({{"op","move"},{"node_ref",id},{"parent_ref",old}});
    CHECK(find(old,"测量.md")["node_ref"]==id && find(dir,"测量.md").is_null());
    call({{"op","read.range"},{"stream_ref",reader["stream_ref"]},{"offset",0},{"length",1}},"stale_target");
    auto newfile=call({{"op","write.begin"},{"parent_ref",dir},{"name","空文件"},{"bytes",0}});
    CHECK(read_all(finish(newfile)["items"][0]["node_ref"]).empty());
    auto binary=call({{"op","write.begin"},{"parent_ref",dir},{"name","小文件"},{"bytes",3}});
    stream_write(binary,string("a\0b",3));
    const string raw=finish(binary)["items"][0]["node_ref"];
    plan({save(raw,1,"不能截断")},"stream_required");
    CHECK(read_all(raw)=="610062");
    auto abort=call({{"op","write.begin"},{"parent_ref",dir},{"name","取消"},{"bytes",12}});
    call({{"op","write.abort"},{"stream_ref",abort["stream_ref"]}});
    finish(abort,"invalid_stream");
    CHECK(find(dir,"取消").is_null());
    call({{"op","write.begin"},{"parent_ref",dir},{"name","太大"},{"bytes",16LL<<30}},"no_space");
    std::puts("FILES binary ranges snapshots move copy history restore revision conflict abort OK");
}

static void recycle(const string& root) {
    const string dir=review(root);
    auto make=mkdir_in(dir,"可恢复");
    make["as"]="new_parent";
    auto made=apply_plan(plan({make,create("new_parent","子文件","你好")}));
    string parent=made.at("items")[0]["node_ref"],child=made.at("items")[1]["node_ref"];
    auto s=call({{"op","read.open"},{"node_ref",child}});
    J trash={{"op","trash"},{"node_ref",parent}};
    auto p=plan({trash});
    CHECK(p["affected"]==2 && read_all(child)==encoded("你好"));
    auto hidden=guarded(p);
    CHECK(hidden["items"][0]["affected"]==2);
    call({{"op","node.stat"},{"node_ref",child}},"not_found");
    call({{"op","read.open"},{"node_ref",child}},"not_found");
    call({{"op","read.range"},{"stream_ref",s["stream_ref"]},{"offset",0},{"length",1}},"stale_target");
    CHECK(call({{"op","query.search"},{"folder_ref",root},{"scope","subtree"},
                {"filter",{{"name","子文件"}}}})["items"].empty());
    auto trashItems=call({{"op","trash.list"}})["items"];
    CHECK(trashItems.size()==1 && trashItems[0]["original_parent_ref"]==dir);
    edit(mkdir_in(dir,"可恢复"));
    plan({J{{"op","restore"},{"node_ref",parent}}},"name_conflict");
    edit({{"op","restore"},{"node_ref",parent},{"name","已恢复"}});
    CHECK(folder(dir,{"已恢复"})==parent && read_all(child)==encoded("你好"));
    auto again=guarded(plan({trash}));
    J purge={{"op","trash.purge"},{"node_ref",parent},{"node_rev",trashItems[0]["node_rev"]}};
    call(purge,"stale_target");
    purge["node_rev"]=again["items"][0]["node_rev"];
    CHECK(guarded(call(purge,"planned"))["items"][0]["purged"]==true);
    CHECK(call({{"op","trash.list"}})["items"].empty());
    call({{"op","node.stat"},{"node_ref",child}},"not_found");
    plan({J{{"op","restore"},{"node_ref",parent}}},"not_trashed");
    CHECK(!find(dir,"可恢复").is_null());
    std::puts("FILES trash nested visibility confirmation collision restore purge OK");
}

static string read_key(const string& dir,const string& name) {
    auto bytes=read_all(find(dir,name).at("node_ref"));
    CHECK(bytes.size()==64);
    string result;
    for(size_t i=0;i<64;i+=2) {
        auto c=char(std::strtol(bytes.substr(i,2).c_str(),nullptr,16));
        CHECK(std::strchr("0123456789abcdef",c)!=nullptr);
        result+=c;
    }
    return result;
}
static void persisted(const string& root) {
    auto dir=review(root);
    auto receipt=call({{"op","operation.status"},{"operation_ref",read_key(dir,"收据")}},"committed");
    CHECK(receipt["items"][1]["node_ref"]==dir);
    string id=receipt.at("items")[3].at("node_ref");
    auto moved=find(folder(dir,{"历史"}),"测量.md");
    CHECK(moved["node_ref"]==id && moved["content_rev"]==4 && moved["favorite"] && moved["tags"][0]=="测试");
    CHECK(read_all(id)==encoded("更新后"));
    CHECK(read_all(find(dir,"数据.bin").at("node_ref"))==encoded(pattern()));
    auto history=call({{"op","version.list"},{"node_ref",id}})["items"];
    CHECK(history.size()==4 && read_all(id,history[3]["version_ref"])==encoded("第一版\n合成正文"));
    CHECK(find(dir,"已恢复").is_null() && call({{"op","trash.list"}})["items"].empty());
    std::puts("FILES cold boot stable references versions content receipts OK");
}

// Only the private, disposable test volume is mounted by this harness.
// Allocate unwritten extents on ext4, never stream 16 GiB into a host disk.
static int reserve_space() {
    const char* path="/files/private/pressure";
    int fd=open(path,O_CREAT|O_EXCL|O_RDWR|O_CLOEXEC,0600);
    CHECK(fd>=0 && !unlink(path));
    N offset=0;
    for(N step=512LL<<20;step>=(64<<10);step/=2) {
        for(;;) {
            struct statvfs s{};
            CHECK(!fstatvfs(fd,&s));
            N available=s.f_bavail*s.f_frsize;
            if (available < step+(512<<10)) break;
            if (fallocate(fd,0,offset,step)) {
                CHECK(errno==ENOSPC);
                break;
            }
            offset+=step;
        }
    }
    CHECK(offset>0);
    return fd;
}
static void pressure_test(const string& root,int fd) {
    const string dir=review(root),id=find(dir,"断电测试").at("node_ref");
    CHECK(call({{"op","volume.status"}})["free_bytes"]<(2<<20));
    call({{"op","write.begin"},{"node_ref",id},{"base_rev",1},{"bytes",8192}},"no_space");
    auto pending=plan({mkdir_in(dir,"失败不残留"),save(id,1,"full")});
    apply_plan(pending,"no_space");
    CHECK(find(dir,"失败不残留").is_null() && read_all(id)==encoded("stable"));
    CHECK(!ftruncate(fd,0) && !close(fd));
    CHECK(call({{"op","volume.status"}})["free_bytes"]>(128<<20));
    auto s=begin(id,1,10);
    call({{"op","operation.cancel"},{"operation_ref",s["operation_ref"]}},"cancelled");
    finish(s,"invalid_stream");
    std::puts("FILES disk-full rollback original retained retry after release OK");
}

// Send a complete commit, deliberately ignore its reply and never replay it.
static void ignore_commit_result(const J& writer) {
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
    sockaddr_un addr{};
    addr.sun_family=AF_UNIX;
    std::strcpy(addr.sun_path,"/run/aios.sock");
    CHECK(fd>=0 && !connect(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)));
    J request={{"op","write.commit"},{"stream_ref",writer.at("stream_ref")}};
    string line="1 system.files "+request.dump()+"\n";
    CHECK(send(fd,line.data(),line.size(),MSG_NOSIGNAL)==ssize_t(line.size()));
    char unused;
    CHECK(recv(fd,&unused,1,MSG_PEEK)==1);
    CHECK(!close(fd));
}

static void disrupt(const string& root,bool commit) {
    const string dir=review(root),id=find(dir,"断电测试").at("node_ref");
    CHECK(read_all(id)==encoded("stable") && stat_node(id)["content_rev"]==1);
    if (!commit) {
        auto pending=begin(id,1,1<<20);
        edit(create(dir,"未提交回执",pending.at("operation_ref")));
        stream_write(pending,"partial");
        CHECK(read_all(id)==encoded("stable"));
        auto newfile=call({{"op","write.begin"},{"parent_ref",dir},{"name","未提交新文件"},{"bytes",14}});
        stream_write(newfile,"partial");
        CHECK(find(dir,"未提交新文件").is_null());
        // Persist even the partially written stages. The next process must clean them.
        sync();
        std::puts("FILES staged writes not yet published");
    } else {
        call({{"op","operation.status"},{"operation_ref",read_key(dir,"未提交回执")}},"unknown");
        CHECK(find(dir,"未提交新文件").is_null());
        auto done=begin(id,1,7);
        edit(create(dir,"提交回执",done.at("operation_ref")));
        stream_write(done,"durable");
        ignore_commit_result(done);
        std::puts("FILES incomplete write recovered, next commit reply discarded");
    }
}
static void recovered(const string& root) {
    const string dir=review(root),id=find(dir,"断电测试").at("node_ref");
    auto result=call({{"op","operation.status"},{"operation_ref",read_key(dir,"提交回执")}},"committed");
    CHECK(result["items"].size()==1 && result["items"][0]["node_ref"]==id);
    CHECK(call({{"op","version.list"},{"node_ref",id}})["items"].size()==2);
    CHECK(stat_node(id)["content_rev"]==2 && read_all(id)==encoded("durable"));
    CHECK(find(dir,"未提交新文件").is_null());
    std::puts("FILES power loss durable commit exactly one version and verified receipt OK");
}

static int audit_blobs(bool damage) {
    DIR* d=opendir("/files/private/blobs");
    CHECK(d);
    int corrupt_fd=-1;
    while (auto* item=readdir(d)) {
        if (item->d_name[0]=='.') continue;
        struct stat st{};
        CHECK(!fstatat(dirfd(d),item->d_name,&st,AT_SYMLINK_NOFOLLOW));
        CHECK(S_ISREG(st.st_mode) && st.st_uid==1005 && !(st.st_mode&077));
        CHECK(std::strncmp(item->d_name,"tmp.",4)!=0);
        if (damage && st.st_size==131109+12) {
            CHECK(corrupt_fd==-1);
            corrupt_fd=openat(dirfd(d),item->d_name,O_RDWR|O_CLOEXEC|O_NOFOLLOW);
            CHECK(corrupt_fd>=0);
        }
    }
    closedir(d);
    return corrupt_fd;
}

// Invoked only after stopping the worker on a throwaway test volume. A
// forward schema and a missing database must not trigger initialization.
static void alter_catalog(const string& phase) {
    const char* catalog="/files/private/catalog.sqlite3";
    CHECK(access("/files/private/fresh",F_OK)<0 && errno==ENOENT);
    if (phase=="future") {
        int fd=open(catalog,O_RDWR|O_NOFOLLOW|O_CLOEXEC);
        unsigned char version[4]{};
        CHECK(fd>=0 && pread(fd,version,4,60)==4 && version[3]==1);
        version[3]=2;
        CHECK(pwrite(fd,version,4,60)==4 && !fsync(fd) && !close(fd));
    } else {
        CHECK(!rename(catalog,"/files/private/test-original.sqlite3"));
    }
}

static N disk_free() {
    struct statvfs v{};
    CHECK(!statvfs("/files",&v));
    return v.f_bavail*v.f_frsize;
}

// Do not build a whole sample file in RAM. A different reproducible pattern
// for each block catches duplication and permutation across transfer calls.
static string transfer_piece(N offset, N count) {
    uint32_t state=uint32_t(offset/16384)+1;
    string data;
    data.reserve(count);
    for (N i=0;i<count;++i) {
        state=state*1664525u+1013904223u;
        data+=char(state>>24);
    }
    return encoded(data);
}

static N clock_ms() {
    timespec now{};
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&now));
    return now.tv_sec*1000LL+now.tv_nsec/1000000;
}

static void transfer_test(const string& root,bool write,bool home) {
    constexpr N total=(8LL<<20)+37, chunk=16384;
    const string dir=folder(root,{"文档"});
    if (write) {
        auto start=clock_ms();
        auto s=call({{"op","write.begin"},{"parent_ref",dir},{"name","original.bin"},{"bytes",total}});
        for (N i=0;i<total;i+=chunk) {
            N n=std::min(chunk,total-i);
            auto result=call({{"op","write.chunk"},{"stream_ref",s.at("stream_ref")},{"offset",i},
                              {"hex",transfer_piece(i,n)}});
            CHECK(result.at("received")==i+n);
        }
        auto committed=finish(s);
        auto elapsed=clock_ms()-start;
        auto id=committed.at("items")[0].at("node_ref");
        CHECK(stat_node(id).at("bytes")==total);
        auto free=disk_free();
        auto copy=edit({{"op","copy"},{"node_ref",id},{"parent_ref",dir},{"name","copy.bin"}});
        CHECK(copy.at("node_ref")!=id);
        // Both entries share a single immutable version. A POSIX home also
        // needs one independently editable regular file per visible entry.
        constexpr N allowance=1LL<<20;
        const N expected=home?total:0, consumed=free-disk_free();
        CHECK(consumed>expected-allowance && consumed<expected+allowance);
        auto trashed=guarded(plan({J{{"op","trash"},{"node_ref",id}}}));
        auto purge=call({{"op","trash.purge"},{"node_ref",id},
                         {"node_rev",trashed.at("items")[0].at("node_rev")}},"planned");
        CHECK(guarded(purge).at("items")[0].at("purged")==true);
        CHECK(free-disk_free()<allowance);
        std::printf("FILES copy allocation matches home=%d bytes=%lld, original space reclaimed OK\n",
                    int(home),static_cast<long long>(consumed));
        std::printf("FILES streamed 8388645 bytes in 513 writes, copy retained after purge OK ms=%lld\n",
                    static_cast<long long>(elapsed));
    } else {
        CHECK(listing(dir).size()==1 && call({{"op","trash.list"}}).at("items").empty());
        auto id=find(dir,"copy.bin").at("node_ref");
        auto start=clock_ms();
        auto s=call({{"op","read.open"},{"node_ref",id}});
        CHECK(s.at("bytes")==total);
        auto ref=s.at("stream_ref").get<string>();
        for (N i=0;i<total;i+=chunk)
            CHECK(read_range(ref,i)==transfer_piece(i,std::min(chunk,total-i)));
        CHECK(read_range(ref,total).empty());
        call({{"op","read.close"},{"stream_ref",ref}});
        std::printf("FILES cold boot verified 8388645 bytes in 513 ranges OK ms=%lld\n",
                    static_cast<long long>(clock_ms()-start));
    }
}

static void expiry_test(const string& root) {
    // No guest clock overrides. Leave a writer behind in an exited process
    // and use a separate observer to measure free space without waking Core.
    N free=disk_free();
    auto proposed=plan({mkdir_in(root,"超时的计划")});
    J q={{"op","folder.list"},{"folder_ref",root},{"limit",1}};
    auto page=call(q);
    q["cursor"]=page.at("cursor");
    J args={{"op","write.begin"},{"parent_ref",root},{"name","expired"},{"bytes",4<<20}};
    auto first=call(args);
    stream_write(first,"pending");
    auto pid=fork();
    CHECK(pid>=0);
    if (!pid) {
        for(int i=0;i<15;++i) {
            args["name"]="c"+std::to_string(i);
            call(args);
        }
        _exit(0);
    }
    int child=0;
    CHECK(waitpid(pid,&child,0)==pid && WIFEXITED(child) && !WEXITSTATUS(child));
    call(args,"busy");
    CHECK(free-disk_free()>=(63LL<<20));
    std::puts("FILES 16 streams reserved, client exited, 17th rejected OK");
    timespec start{};
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&start));
    auto wait_until=[&](int seconds) {
        timespec end{start.tv_sec+seconds,start.tv_nsec};
        int rc;
        do rc=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&end,nullptr); while (rc==EINTR);
        CHECK(!rc);
    };
    wait_until(123);
    apply_plan(proposed,"stale_plan");
    call(q,"stale_cursor");
    call({{"op","operation.status"},{"operation_ref",first.at("operation_ref")}},"pending");
    CHECK(free-disk_free()>=(63LL<<20));
    std::puts("FILES plans and cursors expired, uncommitted writes still reserved OK");
    wait_until(310);
    // First check the filesystem itself. A normal files call expires old
    // resources too and could mask a broken idle cleanup timer.
    CHECK(disk_free()>=free-(1LL<<20));
    finish(first,"invalid_stream");
    call({{"op","operation.status"},{"operation_ref",first.at("operation_ref")}},"unknown");
    CHECK(listing(root).size()==4);
    auto fresh=call(args);
    call({{"op","write.abort"},{"stream_ref",fresh.at("stream_ref")}});
    std::puts("FILES idle cleanup reclaimed reservations without any further requests OK");
}

#include "folder_fixture.hpp"

// Four sample copies, two small text downloads and the background response.
static constexpr size_t expected_downloads=4+2+1;
// A new process after power-off checks the actual destinations and all bytes.
static void download_audit(const string& root){
    auto downloads=folder(root,{"下载"}), projects=folder(root,{"项目"});
    CHECK(listing(downloads).size()==expected_downloads && listing(projects).size()==2);
    for(const char* name:{"orbit-sample.bin","orbit-sample (1).bin","orbit-sample (2).bin","orbit-sample (3).bin"}){
        auto f=find(downloads,name);
        CHECK(!f.is_null()&&read_all(f.at("node_ref"))==encoded(pattern()));
    }
    CHECK(read_all(find(downloads,"notes.txt").at("node_ref"))==encoded("Notes: Orbit download test / 8119\n"));
    CHECK(read_all(find(downloads,"记录.txt").at("node_ref"))==encoded("Notes: Orbit download test / 8119\n"));
    auto slow=call({{"op","read.open"},{"node_ref",find(downloads,"slow.bin").at("node_ref")}});
    CHECK(slow.at("bytes")==2097152);
    const string stream=slow.at("stream_ref");
    for(unsigned i=0;i<128;++i)
        CHECK(read_range(stream,i*16384)==encoded(string(16384,char(i))));
    call({{"op","read.close"},{"stream_ref",stream}});
    CHECK(read_all(find(projects,"custom.bin").at("node_ref"))==encoded(pattern()));
    auto nested=folder(projects,{"exports"});
    CHECK(listing(nested).size()==1);
    CHECK(read_all(find(nested,"notes.txt").at("node_ref"))==encoded("Notes: Orbit download test / 8119\n"));
    CHECK(listing(root).size()==4);
}

// Compare the downloaded package to the exact approved build in an offline
// boot. Never launch changing network content in the next graphical boot.
static void download_package(const string& root){
    auto files=listing(folder(root,{"下载"}));
    CHECK(files.size()==1);
    auto name=files[0].at("name").get<string>();
    CHECK(name.size()>4&&name.substr(name.size()-4)==".deb");
    auto r=call({{"op","read.open"},{"node_ref",files[0].at("node_ref")}});
    N total=r.at("bytes");
    int original=open("/test-expected.deb",O_RDONLY|O_CLOEXEC);
    CHECK(original>=0&&total>0&&lseek(original,0,SEEK_END)==total);
    int fd=memfd_create("download-compare",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    CHECK(fd>=0&&!ftruncate(fd,total)&&!fcntl(fd,F_ADD_SEALS,aios::files::fixed));
    for(N offset=0;offset<total;){
        N n=std::min<N>(aios::files::block_limit,total-offset);
        auto result=call({{"op","read.block"},{"stream_ref",r.at("stream_ref")},
            {"offset",offset},{"length",n}},"ok",__LINE__,fd);
        string a(n,0),b(n,0);
        CHECK(result.at("offset")==offset&&result.at("length")==n);
        CHECK(pread(fd,a.data(),n,offset)==n&&pread(original,b.data(),n,offset)==n&&a==b);
        offset+=n;
    }
    call({{"op","read.close"},{"stream_ref",r.at("stream_ref")}});
    close(original);close(fd);
    std::printf("APPS full package comparison OK bytes=%lld\n",(long long)total);
}
static void download_public(const string& root){
    auto items=listing(folder(root,{"下载"}));
    CHECK(items.size()==1);
    auto name=items[0].at("name").get<string>();
    CHECK(name.find("sqlite-amalgamation-")==0 && name.size()>4 && name.substr(name.size()-4)==".zip");
    FILE* expected=std::fopen("/test-expected.zip","rb");
    CHECK(expected);
    auto s=call({{"op","read.open"},{"node_ref",items[0].at("node_ref")}});
    string ref=s.at("stream_ref");
    char buf[16384];
    N offset=0;
    while(size_t count=std::fread(buf,1,sizeof buf,expected)){
        CHECK(read_range(ref,offset)==encoded(string(buf,count)));
        offset+=count;
    }
    CHECK(!std::ferror(expected)&&std::feof(expected)&&offset>0&&offset==s.at("bytes"));
    std::fclose(expected);
    call({{"op","read.close"},{"stream_ref",ref}});
    std::printf("FILES public artifact verified bytes=%lld\n",(long long)offset);
}

// Resolve collisions at commit, even when two open streams saw an empty folder.
static void download_core(const string& root){
    const auto dest=folder(root,{"项目"});
    J q={{"op","write.begin"},{"parent_ref",dest},{"name","样片.bin"},{"bytes",1},
         {"on_conflict","keep_both"}};
    auto a=call(q),b=call(q);
    stream_write(a,"a");stream_write(b,"b");
    auto commit=[&](const J& r,const string& name){
        auto receipt=call({{"op","write.commit"},{"stream_ref",r.at("stream_ref")}},"committed");
        CHECK(call({{"op","operation.status"},{"operation_ref",r.at("operation_ref")}},"committed")==receipt);
        CHECK(receipt["items"][0]["name"]==name);
        return receipt["items"][0]["node_ref"].get<string>();
    };
    auto first=commit(b,"样片.bin");
    CHECK(read_all(first)==encoded("b"));
    CHECK(read_all(commit(a,"样片 (1).bin"))==encoded("a"));
    auto plain=q;plain.erase("on_conflict");call(plain,"name_conflict");
    auto bad=q;bad["on_conflict"]="replace";call(bad,"invalid");
    call({{"op","write.begin"},{"node_ref",first},{"base_rev",1},{"bytes",0},{"on_conflict","keep_both"}},"invalid");
    q["bytes"]=0;
    CHECK(read_all(commit(call(q),"样片 (2).bin")).empty());
    CHECK(read_all(first)==encoded("b"));
    string longName;
    for(int i=0;i<83;++i)longName+="图";
    q["name"]=longName+".jpeg";
    commit(call(q),longName+".jpeg");
    commit(call(q),longName.substr(0,246)+" (1).jpeg");
    auto pref=[](const J& request){return J::parse(core.settings(request.dump()));};
    auto original=pref({{"op","downloads_get"}});
    CHECK(original.at("ok")==true&&original.at("ask")==true);
    auto stale=pref({{"op","downloads_set"},{"rev",0},{"ask",false}});
    CHECK(stale.at("error")=="stale");
    CHECK(pref({{"op","downloads_get"}})==original);
}

// An offline overlay imports signed-index test packages through the ordinary
// user file API. The later UI and reboot tests use the unmodified guest.
static void block_guards(const string& dir) {
    using namespace aios::files;
    Upload sealed("abcd");
    int scratch=memfd_create("files-test",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    int other=open("/dev/null",O_RDWR|O_CLOEXEC);
    CHECK(scratch>=0&&sealed.fd>=0&&other>=0&&!ftruncate(scratch,4));
    auto begin=call({{"op","write.begin"},{"parent_ref",dir},{"name","guard-test"},{"bytes",4}});
    J write={{"op","write.block"},{"stream_ref",begin.at("stream_ref")},{"length",4},{"offset",0}};
    call(write,"invalid_buffer",__LINE__);
    call(write,"invalid_buffer",__LINE__,other);
    call(write,"invalid_buffer",__LINE__,scratch);
    write["offset"]=1;
    call(write,"invalid_offset",__LINE__,sealed.fd);
    write["offset"]=0;write["length"]=5;
    call(write,"invalid_length",__LINE__,sealed.fd);
    write["length"]=3;
    call(write,"invalid_buffer",__LINE__,sealed.fd);
    write["length"]=4;
    CHECK(!fcntl(scratch,F_ADD_SEALS,fixed));
    call(write,"invalid_buffer",__LINE__,scratch);
    call({{"op","write.abort"},{"stream_ref",begin.at("stream_ref")}},"invalid_buffer",__LINE__,sealed.fd);
    call({{"op","write.abort"},{"stream_ref",begin.at("stream_ref")}});
    CHECK(listing(dir).empty());
    close(scratch);close(other);
}

static void read_guards(const string& id){
    using namespace aios::files;
    auto r=call({{"op","read.open"},{"node_ref",id}});
    auto length=r.at("bytes").get<N>();
    CHECK(length>=4);
    int fd=memfd_create("files-test",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    CHECK(fd>=0&&!ftruncate(fd,length));
    J q={{"op","read.block"},{"stream_ref",r.at("stream_ref")},{"length",4},{"offset",0}};
    call(q,"invalid_buffer",__LINE__,fd);
    CHECK(!fcntl(fd,F_ADD_SEALS,fixed));
    q["offset"]=length-3;
    call(q,"invalid_range",__LINE__,fd);
    q["offset"]=0;
    call(q,"ok",__LINE__,fd);
    char bytes[4]={};
    CHECK(pread(fd,bytes,4,0)==4&&!memcmp(bytes,"AIOS",4));
    CHECK(!fcntl(fd,F_ADD_SEALS,frozen));
    call(q,"invalid_buffer",__LINE__,fd);
    call({{"op","read.close"},{"stream_ref",r.at("stream_ref")}});
    close(fd);
    std::puts("APPS invalid fd, unsealed upload, bounds, fixed output and caller permissions OK");
}

static void seed_apps(const string& root,bool previews) {
    const auto dir=folder(root,{"下载"});
    CHECK(listing(dir).empty());
    block_guards(dir);
    std::vector<const char*> samples={"01-note.txt","02-image.png","03-bad.deb"};
    if(previews)samples.insert(samples.end(),{"04-photo.jpg","05-data.bin"});
    else samples.insert(samples.end(),{"04-other.deb","05-browser.deb","06-editor.deb",
                                       "07-traversal.deb","08-chrome.deb"});
    if(previews&&access("/test-06-guide.pdf",F_OK)==0)samples.push_back("06-guide.pdf");
    for(const char* name:samples){
        string path=string("/test-")+name;
        struct stat st{};
        if(stat(path.c_str(),&st)){CHECK(!strcmp(name,"08-chrome.deb")&&errno==ENOENT);continue;}
        CHECK(st.st_size>0&&st.st_size<(512LL<<20));
        FILE* input=fopen(path.c_str(),"rb");CHECK(input);
        auto writer=call({{"op","write.begin"},{"parent_ref",dir},{"name",name},{"bytes",st.st_size}});
        N progress=0,stamp=clock_ms();
        while(progress<st.st_size){
            string block(std::min<N>(aios::files::block_limit,st.st_size-progress),'\0');
            CHECK(fread(block.data(),1,block.size(),input)==block.size());
            aios::files::Upload buffer(block);
            CHECK(buffer.fd>=0);
            auto result=call({{"op","write.block"},{"stream_ref",writer.at("stream_ref")},
                             {"offset",progress},{"length",block.size()}},"ok",__LINE__,buffer.fd);
            progress+=block.size();
            CHECK(result.at("received")==progress);
            if(!(progress%33554432))std::printf("APPS test import progress=%lld\n",(long long)progress);
        }
        CHECK(!fclose(input));
        auto record=finish(writer);
        if(!strcmp(name,"01-note.txt"))read_guards(record.at("items")[0].at("node_ref"));
        std::printf("APPS test import bytes=%lld ms=%lld\n",(long long)progress,(long long)(clock_ms()-stamp));
    }
}

// Old catalog + an independently populated POSIX home, on a disposable disk.
// This phase runs only in the private test overlay, without a GUI or model.
static void old_terminal_home() {
    // Simulate power loss after the old service file became visible, before
    // its identity was committed. Leave a real ext4 entry and a pending move.
    int pending=open("/files/private/home.pending",O_CREAT|O_EXCL|O_WRONLY,0600);
    CHECK(pending>=0&&!fchown(pending,1005,1005));
    CHECK(!mkdir("/files/.aios-apps",0700));
    CHECK(!mkdir("/files/.aios-apps/terminal",0700));
    CHECK(!chown("/files/.aios-apps/terminal",1012,1012));
    CHECK(!chroot("/files/.aios-apps/terminal")&&!chdir("/"));
    CHECK(!setgroups(0,nullptr)&&!setgid(1012)&&!setuid(1012));
    auto file=[](const char* path,const char* data){
        int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
        CHECK(fd>=0&&write(fd,data,strlen(data))==ssize_t(strlen(data))&&!close(fd));
    };
    CHECK(!mkdir("下载",0700)&&!mkdir("文档",0700));
    file("下载/report.txt","shell");
    file("下载/report (2).txt","interrupted");
    struct statx data{};
    CHECK(!statx(AT_FDCWD,"下载/report (2).txt",AT_SYMLINK_NOFOLLOW,STATX_BTIME|STATX_INO,&data));
    string identity=std::to_string(data.stx_ino)+":"+std::to_string(data.stx_btime.tv_sec)+"."+
                    std::to_string(data.stx_btime.tv_nsec);
    string slot(32,'b');
    auto log=J{{"operation",string(32,'a')},{"migration",true},
        {"steps",J::array({J{{"discard",slot},{"dir",false}},
               J{{"op","move"},{"at",slot},{"to","./下载/report (2).txt"},{"expect",identity}}})}}.dump();
    CHECK(write(pending,log.data(),log.size())==ssize_t(log.size())&&!fsync(pending)&&!close(pending));
    file("文档/group","keep");
    CHECK(!mkdir(".config",0700)&&!mkdir(".cache",0700));
    file(".config/hidden-result.txt","private");
    CHECK(!mkdir(".config/locked",0700));
    file(".config/locked/unreadable.txt","denied");
    CHECK(!chmod(".config/locked",0000));
    file(".ztest","dot");
    CHECK(!symlink("/files/private","outside")&&!symlink("下载","alias")&&!mkfifo("blocked",0600));
    file("link-one","one");
    CHECK(!link("link-one","link-two"));
}

// While the authenticated UI holds a plan or read stream, operate as the
// real terminal user. No file service descriptor enters the POSIX actor.
static int home_writer() {
    int ends[2];
    CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,ends));
    auto pid=fork();
    CHECK(pid>=0);
    if(pid){
        close(ends[1]);
        return ends[0];
    }
    close(ends[0]);
    CHECK(!chroot("/files/.aios-apps/terminal")&&!chdir("/"));
    CHECK(!setgroups(0,nullptr)&&!setgid(1012)&&!setuid(1012));
    char c;
    while(read(ends[1],&c,1)==1){
        if(c=='s'){
            CHECK(!mkdir("race-a",0700)&&!mkdir("race-b",0700));
            int fd=open("race-a/live.txt",O_CREAT|O_EXCL|O_WRONLY,0600);
            CHECK(fd>=0&&write(fd,"live",4)==4&&!close(fd));
        }else if(c=='m')CHECK(!rename("race-a/live.txt","race-b/moved.txt"));
        else if(c=='e'){
            int fd=open("race-b/moved.txt",O_WRONLY);
            CHECK(fd>=0&&write(fd,"edit",4)==4&&!close(fd));
        }else if(c=='p')CHECK(!chmod("race-b",0000));
        else if(c=='x')CHECK(!chmod("race-b",0400));
        else if(c=='w'){
            CHECK(!chmod("race-b",0700)&&!mkdir("race-b/locked",0700));
            int fd=open("race-b/locked/keep.txt",O_CREAT|O_EXCL|O_WRONLY,0600);
            CHECK(fd>=0&&write(fd,"keep",4)==4&&!close(fd)&&!chmod("race-b/locked",0500));
        }else if(c=='r'){
            CHECK(!chmod("race-b/locked",0700)&&!unlink("race-b/locked/keep.txt")&&!rmdir("race-b/locked"));
        }
        else if(c=='d')CHECK(!unlink("race-b/moved.txt")&&!rmdir("race-a")&&!rmdir("race-b"));
        else _exit(1);
        CHECK(write(ends[1],&c,1)==1);
    }
    _exit(0);
}

static void conflicts(const string& root,int actor) {
    auto terminal=[actor](char c){
        char result=0;
        CHECK(write(actor,&c,1)==1&&read(actor,&result,1)==1&&result==c);
    };
    terminal('s');
    auto a=folder(root,{"race-a"}),b=folder(root,{"race-b"});
    string id=find(a,"live.txt").at("node_ref");
    auto p=plan({J{{"op","rename"},{"name","should-not-exist.txt"},{"node_ref",id}}});
    terminal('m');
    apply_plan(p,"stale_plan");
    CHECK(find(a,"live.txt").is_null()&&find(b,"moved.txt").at("node_ref")==id);
    auto reader=call({{"op","read.open"},{"node_ref",id}}).at("stream_ref");
    terminal('e');
    call({{"op","read.range"},{"stream_ref",reader},{"offset",0},{"length",4}},"stale_content");
    call({{"op","read.close"},{"stream_ref",reader}});
    CHECK(read_all(id)==encoded("edit"));
    terminal('p');
    call({{"op","folder.list"},{"folder_ref",b}},"denied");
    call({{"op","node.stat"},{"node_ref",id}},"not_found");
    CHECK(call({{"op","query.search"},{"folder_ref",root},{"scope","subtree"},
                {"filter",{{"name","moved.txt"}}}}).at("items").empty());
    // Read on a directory without search must not disable the whole home.
    terminal('x');
    CHECK(find(root,"race-b").at("node_ref")==b);
    call({{"op","folder.list"},{"folder_ref",b}},"denied");
    terminal('w');
    CHECK(find(b,"moved.txt").at("node_ref")==id&&read_all(id)==encoded("edit"));
    // This tree can be moved into the trash. Its children cannot be
    // unlinked, so the purge must not commit or block unrelated work.
    auto trashed=guarded(plan({J{{"op","trash"},{"node_ref",b}}})).at("items")[0];
    call({{"op","trash.purge"},{"node_ref",b},{"node_rev",trashed.at("node_rev")}},"denied");
    CHECK(find(root,"race-a").at("node_ref")==a);
    edit({{"op","restore"},{"node_ref",b}});
    CHECK(read_all(find(folder(b,{"locked"}),"keep.txt").at("node_ref"))==encoded("keep"));
    terminal('r');
    CHECK(find(b,"moved.txt").at("node_ref")==id&&read_all(id)==encoded("edit"));
    terminal('d');
    CHECK(find(root,"race-b").is_null());
    call({{"op","node.stat"},{"node_ref",id}},"not_found");
    close(actor);
    int status;
    CHECK(wait(&status)>0&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    auto writer=call({{"op","write.begin"},{"parent_ref",root},{"name","blocked"},
                      {"bytes",0},{"on_conflict","keep_both"}});
    CHECK(finish(writer).at("items").at(0).at("name")=="blocked (1)");
    std::puts("FILES home stale plan, read invalidation, chmod, rename and outside rm OK");
}

static void old_catalog(const string& root) {
    const auto downloads=folder(root,{"下载"});
    string file=edit(create(downloads,"report.txt","draft")).at("node_ref");
    edit(save(file,1,"archived"));
    edit({{"op","favorite"},{"node_ref",file},{"enabled",true}});
    edit(create(downloads,"report (1).txt","one"));
    auto group=edit(mkdir_in(folder(root,{"文档"}),"group")).at("node_ref");
    edit(create(group,"deep.txt","nested"));
    edit(create(folder(root,{"项目"}),"saved-ref",file));
    auto recycled=edit(create(folder(root,{"图片"}),"recycled.txt","recover")).at("node_ref");
    guarded(plan({J{{"op","trash"},{"node_ref",recycled}}}));
}

static void check_home(const string& root,bool final) {
    const auto downloads=folder(root,{"下载"});
    CHECK(listing(downloads).size()==3);
    string shell=find(downloads,"report.txt").at("node_ref");
    CHECK(read_all(shell)==encoded("shell"));
    CHECK(read_all(find(downloads,"report (1).txt").at("node_ref"))==encoded("one"));
    auto renamed=find(downloads,"report (2).txt");
    CHECK(renamed.at("favorite")==true);
    string id=renamed.at("node_ref");
    CHECK(read_all(find(folder(root,{"项目"}),"saved-ref").at("node_ref"))==encoded(id));
    auto history=call({{"op","version.list"},{"node_ref",id}}).at("items");
    CHECK(history.size()==2&&read_all(id)==encoded("archived")&&
          read_all(id,history[1].at("version_ref"))==encoded("draft"));
    auto docs=folder(root,{"文档"});
    CHECK(read_all(find(docs,"group").at("node_ref"))==encoded("keep"));
    CHECK(read_all(find(folder(docs,{"group (1)"}),"deep.txt").at("node_ref"))==encoded("nested"));
    for(auto name:{"alias","outside","blocked","link-one","link-two"})
        CHECK(find(root,name).is_null());
    J query={{"op","query.search"},{"scope","subtree"},{"folder_ref",root},
             {"filter",{{"name","hidden-result"},{"include_hidden",false}}}};
    CHECK(call(query)["items"].empty());
    query["filter"]["include_hidden"]=true;
    CHECK(call(query)["items"].size()==1);
    query["filter"]["include_hidden"]=0;
    call(query,"invalid_filter");
    CHECK(!find(root,".config").is_null()&&!find(root,".cache").is_null());
    call({{"op","folder.list"},{"folder_ref",folder(root,{".config","locked"})}},"denied");
    if(final){
        CHECK(find(root,"fromcard.txt").is_null()&&find(root,"fromui").is_null());
        CHECK(find(root,"00-both").at("kind")=="folder");
        CHECK(read_all(find(root,"00-shell.txt").at("node_ref"))==encoded("created\n"));
        // Native revisions are pinned only on explicit edits/copies.
        auto rev=stat_node(shell).at("content_rev");
        string copy=edit({{"op","copy"},{"node_ref",shell},{"parent_ref",docs},{"name","dup.txt"}}).at("node_ref");
        CHECK(read_all(copy)==encoded("shell"));
        edit(save(shell,rev,"changed"));
        auto versions=call({{"op","version.list"},{"node_ref",shell}}).at("items");
        CHECK(versions.size()==2&&read_all(shell)==encoded("changed"));
        CHECK(read_all(shell,versions[1].at("version_ref"))==encoded("shell"));
    }else{
        auto trashed=call({{"op","trash.list"}}).at("items");
        CHECK(trashed.size()==1);
        string recycled=trashed[0].at("node_ref");
        edit({{"op","restore"},{"node_ref",recycled}});
        CHECK(read_all(recycled)==encoded("recover"));
        // The second op would collide with a special entry omitted from the
        // listing. Neither the first file nor a receipt may survive rollback.
        auto tx=plan({create(root,"rollback.txt","one"),create(root,"blocked","two")});
        apply_plan(tx,"name_conflict");
        CHECK(find(root,"rollback.txt").is_null());
    }
}

int main(int argc,char* argv[]) {
    std::setbuf(stdout,nullptr);
    CHECK(argc==2);
    string phase=argv[1];
    for (int i=0;i<200 && access("/run/aios.sock",F_OK);++i) usleep(50000);
    CHECK(!access("/run/aios.sock",F_OK));
    if (phase=="home-posix") {
        old_terminal_home();
        std::puts("FILES TEST OK home-posix");
        return 0;
    }
    int fd=-1;
    if (phase=="downloads-empty" || phase=="downloads-audit" || phase=="downloads-public") {
        // Before entering the client UID, check that shutdown already
        // removed the drop. This boot has no WebKit process or cleanup.
        struct stat st{};
        CHECK(lstat("/files/.orbit-incoming/current",&st)<0 && errno==ENOENT);
        audit_blobs(false);
    }
    if (phase=="future" || phase=="missing-db") alter_catalog(phase);
    if (phase=="home-final") fd=home_writer();
    if (phase=="pressure") fd=reserve_space();
    if (phase=="audit" || phase=="damage") fd=audit_blobs(phase=="damage");
    CHECK(!setgroups(0,nullptr) && !setgid(1000) && !setuid(1000));
    CHECK(access("/files/private",R_OK)<0);
    if (phase=="foreign") {
        CHECK(core.files(R"({"op":"root.get"})").empty());
        std::puts("FILES same-uid foreign client denied OK");
        return 0;
    }
    if (phase=="future" || phase=="missing-db") {
        const char* expected=phase=="future" ? "schema_mismatch" : "no_catalog";
        CHECK(call({{"op","volume.status"}},expected).at("status")=="offline");
        call({{"op","root.get"}},expected);
        std::printf("FILES TEST OK %s\n",phase.c_str());
        return 0;
    }
    auto status=call({{"op","volume.status"}});
    CHECK(status.at("state")== (phase=="read-only" ? "read_only" : "ready"));
    auto root=root_id();
    if (phase=="home-legacy") {
        CHECK(!status.value("home",false));
        old_catalog(root);
    } else if (phase=="home-import" || phase=="home-final") {
        CHECK(status.value("home",false));
        check_home(root,phase=="home-final");
        if (phase=="home-final") conflicts(root,fd);
    } else if (phase=="apps-seed" || phase=="apps-previews") seed_apps(root,phase=="apps-previews");
    else if (phase=="apps-web") download_package(root);
    else if (phase=="downloads-audit") download_audit(root);
    else if (phase=="downloads-empty") {
        CHECK(listing(folder(root,{"下载"})).empty() && listing(root).size()==4);
    }
    else if (phase=="downloads-public") download_public(root);
    else if (phase=="downloads-move") {
        edit({{"op","rename"},{"node_ref",folder(root,{"下载"})},{"name","archive"}});
        auto p=J::parse(core.settings(R"({"op":"downloads_get"})"));
        auto r=J::parse(core.settings(J{{"op","downloads_set"},{"ask",false},{"rev",p.at("rev")}}.dump()));
        CHECK(r.at("ok")==true && r.at("ask")==false);
    } else if (phase=="downloads-fallback") {
        auto archive=folder(root,{"archive"});
        CHECK(find(root,"下载").is_null() && listing(archive).size()==expected_downloads);
        CHECK(find(archive,"slow.bin").at("bytes")==2097152);
        CHECK(read_all(find(root,"orbit-sample.bin").at("node_ref"))==encoded(pattern()));
    }
    else if (phase=="downloads-core") download_core(root);
    else if (phase=="folders-demo") demo_cards(root);
    else if (phase=="folders-seed") seed_cards(root);
    else if (phase=="folders-pages") check_pages(root);
    else if (phase=="folders-audit" || phase=="folders-replace") audit_cards(root,phase=="folders-replace");
    else if (phase=="folders-empty") {
        CHECK(read_cards().empty());
        CHECK(call({{"op","volume.status"}}).at("seq")==12);
    } else if (phase=="expiry") {
        expiry_test(root);
    } else if (phase=="upload" || phase=="download") {
        transfer_test(root,phase=="upload",status.at("home").get<bool>());
    } else if (phase=="create") {
        create_tree(root);
        paging(root);
        streams(root);
        recycle(root);
        edit(create(review(root),"断电测试","stable"));
    } else if (phase=="read-only") {
        persisted(root);
        plan({mkdir_in(root,"不可写")},"read_only");
        call({{"op","write.begin"},{"parent_ref",root},{"name","不可写"},{"bytes",1}},"read_only");
        CHECK(find(root,"不可写").is_null());
    } else if (phase=="pressure") {
        pressure_test(root,fd);
    } else if (phase=="partial" || phase=="lost") {
        disrupt(root,phase=="lost");
    } else if (phase=="audit" || phase=="paused" || phase=="restart") {
        persisted(root);
        recovered(root);
    } else if (phase=="damage") {
        CHECK(fd>=0);
        auto id=find(review(root),"数据.bin").at("node_ref");
        auto s=call({{"op","read.open"},{"node_ref",id}});
        char byte;
        CHECK(pread(fd,&byte,1,70000)==1);
        byte^=1;
        CHECK(pwrite(fd,&byte,1,70000)==1 && !fsync(fd) && !close(fd));
        CHECK(read_range(s.at("stream_ref"),0,1)=="00");
        call({{"op","read.range"},{"stream_ref",s.at("stream_ref")},{"offset",65536},{"length",1}},"corrupt");
        call({{"op","read.open"},{"node_ref",id}},"corrupt");
        plan({J{{"op","copy"},{"node_ref",id},{"parent_ref",root}}},"corrupt");
        auto moved=find(folder(review(root),{"历史"}),"测量.md").at("node_ref");
        auto versions=call({{"op","version.list"},{"node_ref",moved}}).at("items");
        plan({J{{"op","restore_version"},{"node_ref",moved},{"base_rev",4},
                {"version_ref",versions[2]["version_ref"]}}},"corrupt");
        CHECK(read_all(moved)==encoded("更新后"));
        recovered(root);
        std::puts("FILES damaged block detected without exposing partial bytes OK");
    } else error(__LINE__);
    std::printf("FILES TEST OK %s\n",phase.c_str());
    if (phase=="lost" || phase=="partial") for(;;) pause();
    return 0;
}
