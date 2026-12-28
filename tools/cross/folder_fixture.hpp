// Compiled only into a temporary, offline QEMU fixture. It is never present
// while QMP drives the real file card or when an ordinary image is packed.
#include "folder_jobs.hpp"

static J read_cards() {
    auto raw=core.desktop("read folders 0");
    if(raw=="empty")return J::array();
    CHECK(raw.rfind("done ",0)==0);
    auto doc=J::parse(raw.substr(5),nullptr,false);
    CHECK(doc.is_object() && doc.at("v")==1 && doc.at("items").is_array());
    return doc.at("items");
}

// A separate, explicit offline playground. Only accept a brand-new pair.
// The ordinary guest is subsequently booted with no fixture in its image.
static void demo_cards(const string& root) {
    CHECK(read_cards().empty()&&call({{"op","volume.status"}}).at("seq")==1);
    auto project=mkdir_in(folder(root,{"项目"}),"摄影笔记");project["as"]="new_photos";
    auto night=mkdir_in("new_photos","夜景");night["as"]="new_night";
    auto review=mkdir_in("new_photos","评审");review["as"]="new_review";
    auto items=apply_plan(plan({project,night,review,
        create("new_photos","一周拍摄计划.md","周六拍日落，周日整理样片。"),
        create("new_photos","人像调色.md","傍晚逆光拍人像，保留肤色。"),
        create("new_photos","设备清单.txt","相机、三脚架、备用电池。"),
        create("new_night","高感测试.md","对比桥下阴影和霓虹灯。"),
        create("new_review","调色反馈.md","保留路灯的暖色。")})).at("items");
    CHECK(items.size()==8);
    auto star=[&](int i)->J{return {{"op","favorite"},{"node_ref",items[i].at("node_ref")},{"enabled",true}};};
    apply_plan(plan({star(3),star(6),star(7),
        J{{"op","tag"},{"node_ref",items[4].at("node_ref")},{"tag","待整理"},{"present",true}}}));
    J left={{"root",root},{"dir",items[0].at("node_ref")},{"anchor",""},{"rect",{0,15,75,66}},
            {"min",false},{"max",false},{"tree",true},{"icons",false},{"sort",0},{"desc",false},
            {"deep",false},{"type",0},{"size",0},{"when",0},{"fav",false},{"query",J::array({"",""})}};
    J right=left;
    right["rect"][0]=80;
    right["deep"]=right["icons"]=right["fav"]=true;
    J doc={{"v",1},{"items",J::array({left,right})}};
    auto data=doc.dump(-1,' ',true);
    CHECK(core.desktop("write folders 0 "+std::to_string(data.size())+" "+data)=="saved");
    CHECK(read_cards()==doc.at("items"));
}

static void validate_cards(const string& root) {
    CHECK(read_cards().empty());
    auto write=[](const J& items,const char* expected) {
        J d={{"v",1},{"items",items}};
        auto data=d.dump(-1,' ',true);
        CHECK(core.desktop("write folders 0 "+std::to_string(data.size())+" "+data)==expected);
    };
    auto q=J::array({"文件名 • 条件","关注"});
    J entry={{"root",root},{"dir",root},{"anchor",""},{"rect",{0,15,75,66}},{"min",false},
             {"max",false},{"tree",true},{"icons",false},{"sort",0},{"desc",false},
             {"deep",true},{"type",1},{"size",0},{"when",0},{"fav",false},{"query",q}};
    auto one=J::array({entry});
    write(one,"saved");
    CHECK(read_cards()==one);
    auto bad=[&](const char* key,J value){
        auto row=entry;row[key]=std::move(value);
        write(J::array({row}),"invalid");
        CHECK(read_cards()==one);
    };
    bad("dir","/");bad("root","");bad("anchor","..");
    bad("rect",J::array({10,5,75,66}));bad("rect",J::array({1,6,59,48}));
    bad("sort",4);bad("deep",0);bad("type",-1);bad("size",3);bad("when",1.1);
    bad("query",0);bad("query",J::array({"query\n","tag"}));
    bad("query",J::array({string(161,'x'),""}));bad("query",J::array({"",string(41,'y')}));
    bad("token","test");bad("data","forbidden");bad("action","create_text");
    auto many=J::array();
    for(int i=0;i<8;++i){entry["query"][0]=std::to_string(i);many.push_back(entry);}
    write(many,"saved");
    CHECK(read_cards()==many);
    many.push_back(entry);
    write(many,"invalid");
    CHECK(core.desktop("read folders 1")=="invalid");
    CHECK(core.desktop("write folders 1 1 x")=="invalid");
    CHECK(core.desktop("write folders 0 22 x")=="invalid");
    CHECK(read_cards().size()==8);
    write(J::array(),"saved");
    CHECK(read_cards().empty());
    std::puts("PASS folders private slot, eight distinct queries, atomic rejection and close");
}

static void seed_cards(const string& root) {
    validate_cards(root);
    const string projects=folder(root,{"项目"}),downloads=folder(root,{"下载"});
    auto camera=mkdir_in(projects,"相机固件");camera["as"]="new_cam";
    auto reviews=mkdir_in("new_cam","评审");reviews["as"]="new_review";
    auto past=mkdir_in("new_review","历史");past["as"]="new_old";
    // The suffixes exercise metadata filtering. No PDF decoder is involved.
    apply_plan(plan({camera,reviews,past,
        create("new_cam","plan.md","private-fixture-3981"),
        create("new_cam","曝光策略.pdf","revision 1"),
        create("new_cam","标定记录.md","revision 2"),
        create("new_cam","进度.txt","local"),
        create("new_review","图纸.pdf","revision 3"),
        create("new_review","评审记录.md","notes"),
        create("new_old","测试报告.pdf","revision 4")}));
    for(int index=0;index<2;++index){
        auto actions=J::array();
        for(int i=index*20;i<(index==0?20:35);++i)
            actions.push_back(create(downloads,"page-"+std::to_string(100+i)+".txt","serial"));
        auto p=call({{"op","change.plan"},{"actions",actions}},"planned");
        CHECK(apply_plan(p).at("items").size()==actions.size());
    }
    CHECK(call({{"op","volume.status"}}).at("seq")==4);
}


// A long pause and cache pressure both return stale_cursor. Force eviction
// without changing the catalog, then exercise the desktop's real read queue.
static void check_cursor_renewal(const string& root,const string& dir,const J& from,const J& dest) {
    using namespace demo::folder;
    usleep(1100000);
    for(int k=0;k<65;++k)call({{"op","folder.list"},{"folder_ref",root},{"limit",1}});
    call({{"op","folder.list"},{"folder_ref",dir},{"limit",32},{"sort","name"},
          {"order","asc"},{"cursor",from.at("cursor")}},
         "stale_cursor");
    Jobs jobs;
    auto turn=[&](const J& source,const J& expected,bool back,bool mismatch){
        Job j;
        j.root=root;j.card=1;j.at.dir=dir;
        j.at.anchor=source.at("items").front().at("node_ref");
        j.revision=source.at("seq");j.pagingBack=back;
        j.pageFirst=j.at.anchor;
        j.pageLast=mismatch?root:source.at("items").back().at("node_ref").get<string>();
        j.cursor=source.at(back?"previous_cursor":"cursor");
        CHECK(jobs.submit(std::move(j)));
        for(int i=0;i<3000;++i){
            auto output=jobs.take();
            if(output.empty()){usleep(10000);continue;}
            CHECK(output.size()==1);
            auto& result=output[0];
            if(mismatch){CHECK(result.error=="stale_cursor");return;}
            CHECK(result.error.empty()&&result.offset==expected.at("offset"));
            CHECK(result.rows.size()==expected.at("items").size());
            for(size_t k=0;k<result.rows.size();++k)
                CHECK(result.rows[k].id==expected.at("items")[k].at("node_ref"));
            return;
        }
        CHECK(false);
    };
    turn(from,dest,false,false);
    turn(dest,from,true,false);
    turn(from,dest,false,true);
    std::puts("PASS folders evicted cursor, safe forward/back renewal and mismatched boundaries");
}

// Exercise stable seek and reverse paging independently of the renderer.
// Each name is synthetic and each transaction uses the normal plan/commit API.
static void check_pages(const string& root) {
    auto directory=folder(root,{"图片"});
    for(int b=0;b<66;++b){
        J actions=J::array();
        for(int i=0;i<32;++i)
            actions.push_back(mkdir_in(directory,"batch-"+std::to_string(10000+32*b+i)));
        auto p=call({{"op","change.plan"},{"actions",actions}},"planned");
        CHECK(apply_plan(p).at("items").size()==32);
    }
    const auto last=folder(directory,{"batch-12111"});
    J query={{"op","folder.list"},{"limit",32},{"folder_ref",directory},
             {"sort","name"},{"order","asc"}};
    auto seek=query;seek["anchor_ref"]=last;
    auto found=call(seek);
    CHECK(found.at("offset")==2080 && found.at("items")[31].at("node_ref")==last);
    CHECK(!found.at("more").get<bool>());
    auto prev=query;
    prev["cursor"]=found.at("previous_cursor");
    auto page=call(prev);
    CHECK(page.at("offset")==2048 && page.at("items")[0].at("name")=="batch-12048");
    prev["cursor"]=page.at("cursor");
    CHECK(call(prev).at("items")==found.at("items"));
    check_cursor_renewal(root,directory,page,found);
    prev["anchor_ref"]=last;
    call(prev,"invalid");
    seek["anchor_ref"]="..";
    call(seek,"invalid");
    seek["anchor_ref"]=folder(root,{"文档"});
    CHECK(call(seek).at("items")==call(query).at("items"));
    seek["anchor_ref"]=last;seek["op"]="query.search";seek["scope"]="subtree";
    seek["filter"]={{"kind","folder"},{"name","batch-12"}};
    CHECK(call(seek).at("offset")==96);
    seek["order"]="desc";
    CHECK(call(seek).at("items")[0].at("node_ref")==last);
    seek["filter"]={{"name","batch-11"}};
    CHECK(call(seek).at("offset")==0);
    // The payload limit may cut a page before the row limit. Test that a
    // reverse page ends exactly where its successor starts, even then.
    auto docs=folder(root,{"文档"});
    for(int i=0;i<36;++i){
        auto id=edit(mkdir_in(docs,"tagged-"+std::to_string(100+i))).at("node_ref");
        J tags=J::array();
        for(int k=0;k<32;++k)tags.push_back({{"op","tag"},{"node_ref",id},{"present",true},
                                            {"tag","重叠标签分页长名称测试用"+std::to_string(k)}});
        apply_plan(call({{"op","change.plan"},{"actions",tags}},"planned"));
    }
    J q={{"op","folder.list"},{"folder_ref",docs},{"limit",32}};
    auto first=call(q);
    CHECK(first.at("items").size()<32 && first.at("more")==true);
    std::set<string> ids;
    auto current=first;
    while(true){
        CHECK(current.at("offset")==ids.size());
        for(auto& row:current["items"])CHECK(ids.insert(row["node_ref"].get<string>()).second);
        auto end=ids.size();
        if(current.at("more")==false)break;
        auto forward=q;forward["cursor"]=current.at("cursor");
        current=call(forward);
        auto backward=q;backward["cursor"]=current.at("previous_cursor");
        auto back=call(backward);
        CHECK(back.at("offset").get<size_t>()+back.at("items").size()==end);
        CHECK(back.at("items").back().at("name")=="tagged-"+std::to_string(99+end));
    }
    CHECK(ids.size()==36);
    auto late=folder(docs,{"tagged-131"});
    q["anchor_ref"]=late;
    CHECK(call(q).at("items").back().at("node_ref")==late);
    std::puts("PASS folders seek 2112 entries, filter scope, escaped rows and backward cursor");
}

static void audit_cards(const string& root,bool replace) {
    auto camera=folder(root,{"项目","相机固件"});
    auto items=read_cards();
    CHECK(items.size()==2);
    auto left=items[0].at("rect")[0]==0?items[0]:items[1];
    auto right=items[0].at("rect")[0]==0?items[1]:items[0];
    for(auto& item:items)CHECK(item.at("root")==root && item.at("dir")==camera);
    CHECK(left.at("type")==3 && left.at("deep")==true && left.at("icons")==false);
    CHECK(left.at("query")==J::array({"",""}));
    CHECK(right.at("icons")==true && right.at("type")==0 && right.at("deep")==false);
    CHECK(right.at("query")==J::array({"brief","blue"}));
    CHECK(right.at("desc")==true && right.at("sort")==0 && right.at("fav")==true);
    CHECK(right.at("when")==1 && right.at("size")==1);
    auto row=find(camera,"brief.md");
    CHECK(find(camera,"plan.md").is_null() && find(camera,"lens.md").is_null());
    CHECK(row.at("favorite")==true && row.at("tags")==J::array({"blue"}));
    CHECK(row.at("content_rev")==1 && read_all(row.at("node_ref"))==encoded("private-fixture-3981"));
    auto child=find(folder(camera,{"samples"}),"team.txt");
    CHECK(child.at("bytes")==0 && child.at("content_rev")==1);
    // Three fixture commits, then two renames, mkdir, create_text, tag and favorite.
    // No browse, failed create, filter, undo, close or restore may add a commit.
    CHECK(call({{"op","volume.status"}}).at("seq")==10);
    if(replace){
        auto projects=folder(root,{"项目"});
        guarded(plan({J{{"op","trash"},{"node_ref",camera}}}));
        auto other=mkdir_in(projects,"相机固件");other["as"]="new_cam";
        // This is a different directory with the same spelling and a PDF.
        // A restore by path would visibly populate the original PDF search.
        apply_plan(plan({other,create("new_cam","替身.pdf","replacement")}));
        auto replacement=folder(root,{"项目","相机固件"});
        CHECK(replacement!=camera&&!find(replacement,"替身.pdf").is_null());
    }
    std::puts("PASS folders original content, independent filters, exact commit count, stable identities");
}
