#pragma once
#include "personal_data.hpp"
#include "personal_sql.hpp"

namespace aios::personal::sql {
// Integer page coordinates and a round brush. W/H are the logical extents
// at the end of this stroke. A resize fits the page uniformly, independent
// of the card's VU grid, origin, resolution and CSS size.
inline bool validStroke(const Json& v){
    if(v.size()!=6||!only(v,{"tool","color","width","w","h","xy"})||
       (v.at("tool")!="pen"&&v.at("tool")!="eraser")||!v.at("color").is_string()||
       !integer(v.at("width"),1,65536)||!integer(v.at("w"),1,262144)||!integer(v.at("h"),1,262144))
        return false;
    const auto& color=v.at("color").get_ref<const string&>();
    if(color.size()!=7||color[0]!='#'||color.find_first_not_of("0123456789abcdefABCDEF",1)!=string::npos)
        return false;
    const auto& xy=v.at("xy");
    if(!xy.is_array()||xy.empty()||xy.size()>4096||xy.size()%2)return false;
    const int width=v.at("w").get<int>(),height=v.at("h").get<int>();
    for(size_t i=0;i<xy.size();i+=2)
        if(!integer(xy[i],0,width)||!integer(xy[i+1],0,height))return false;
    return true;
}

// The cursor is the last applied step, base is the last applied clear.
// Neither projections nor normal view restoration serialize the stroke log.
inline constexpr const char drawingHeads[]=
    "SELECT d.field,d.cursor,d.tail,d.branch,s.base,s.used FROM drawings d LEFT JOIN drawing_steps s "
    "ON d.owner=s.owner AND d.oid=s.oid AND d.field=s.field AND d.cursor=s.position "
    "WHERE d.owner=?1 AND d.oid=?2";
inline bool projectDrawings(sqlite3* db,uid_t uid,const string& key,bool summary,Json& out){
    Statement q(db,drawingHeads);
    q.object(uid,key);
    int rc;
    while((rc=q.step())==SQLITE_ROW){
        if(q.num(1)&&q.isNull(4))return false;
        Json& value=out["drawings"][q.text(0)];
        if(summary)value=true;
        else value["surface"]={{"cursor",q.num(1)},{"tail",q.num(2)},{"branch",q.num(3)},{"base",q.num(4)}};
    }
    return rc==SQLITE_DONE;
}
struct DrawingHead {
    int64_t cursor=0,tail=0,branch=0,base=0,used=0;
    bool read(sqlite3* db,uid_t uid,const string& key,const string& id){
        Statement q(db,(string(drawingHeads)+" AND d.field=?3").c_str());
        if(q.object(uid,key).put(3,id).step()!=SQLITE_ROW||(q.num(1)&&q.isNull(4)))return false;
        cursor=q.num(1);tail=q.num(2);branch=q.num(3);base=q.num(4);used=q.num(5);
        return true;
    }
};

// Called inside the same revision-checked transaction as the owning object.
// Undo and redo move the cursor in O(1) without overwriting the prior page.
inline string drawingAction(sqlite3* db,uid_t uid,const string& key,const string& id,
                            const string& action,const Json& op){
    if(!drawingEdit(action))return "invalid_action";
    const bool stroke=action=="drawing.stroke";
    if(stroke!=op.contains("value")||(stroke&&!validStroke(op.at("value"))))return "invalid_stroke";
    DrawingHead h;
    if(!h.read(db,uid,key,id))return "storage";
    if(action=="drawing.undo"){
        if(!h.cursor)return "nothing_to_undo";
        --h.cursor;
    }else if(action=="drawing.redo"){
        if(h.cursor==h.tail)return "nothing_to_redo";
        ++h.cursor;
    }else{
        const auto payload=stroke?op.at("value").dump():string{};
        if(!stroke&&h.cursor==h.base)return "already_empty";
        if(h.cursor>=INT32_MAX||(stroke&&(h.cursor-h.base>=8192||h.used+int64_t(payload.size())>4*1024*1024)))
            return "drawing_limit";
        if(h.cursor<h.tail){
            Statement truncate(db,"DELETE FROM drawing_steps WHERE owner=?1 AND oid=?2 AND field=?3 AND position>?4");
            if(!truncate.object(uid,key).put(3,id).put(4,h.cursor).done())return "storage";
            ++h.branch;
        }
        h.tail=++h.cursor;
        Statement append(db,"INSERT INTO drawing_steps VALUES(?1,?2,?3,?4,?5,?6,?7)");
        if(!append.object(uid,key).put(3,id).put(4,h.cursor).put(5,stroke?h.base:h.cursor)
                  .put(6,stroke?h.used+int64_t(payload.size()):0).put(7,payload).done())return "storage";
    }
    Statement update(db,"UPDATE drawings SET cursor=?4,tail=?5,branch=?6 WHERE owner=?1 AND oid=?2 AND field=?3");
    return update.object(uid,key).put(3,id).put(4,h.cursor).put(5,h.tail).put(6,h.branch).done()&&
           sqlite3_changes(db)==1?"":"storage";
}

// Called only by the bound local renderer. A page cannot reveal the redo
// tail or ink hidden by a clear, even when requested with an older offset.
inline Json drawingPage(sqlite3* db,uid_t uid,const string& key,const string& id,int from){
    DrawingHead h;
    if(!h.read(db,uid,key,id)||from<h.base||from>=h.cursor)return {{"ok",false},{"error","invalid_range"}};
    Statement q(db,"SELECT position,stroke FROM drawing_steps WHERE owner=?1 AND oid=?2 AND field=?3 "
                   "AND position>?4 AND position<=?5 ORDER BY position LIMIT 128");
    q.object(uid,key).put(3,id).put(4,from).put(5,h.cursor);
    Json rows=Json::array();
    size_t bytes=0;
    while(rows.size()<128&&from+int64_t(rows.size())<h.cursor){
        if(q.step()!=SQLITE_ROW||q.num(0)!=from+1+int64_t(rows.size()))
            return {{"ok",false},{"error","storage"}};
        auto text=q.text(1);
        bytes+=text.size()+1;
        if(bytes>32*1024)break;
        auto value=Json::parse(text,nullptr,false);
        if(!validStroke(value))return {{"ok",false},{"error","storage"}};
        rows.push_back(std::move(value));
    }
    if(rows.empty())return {{"ok",false},{"error","storage"}};
    return {{"ok",true},{"from",from},{"items",std::move(rows)}};
}
} // namespace aios::personal::sql
