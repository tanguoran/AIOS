#include "file_store.hpp"
#include "file_home.hpp"
#include "text.hpp"

#include <algorithm>
#include <set>

namespace aios::files {
namespace {
bool word_list(const Json& filter, const char* k, size_t count, size_t max) {
    if (!filter.contains(k)) return true;
    auto& items = filter.at(k);
    if (!items.is_array() || items.empty() || items.size()>count) return false;
    std::set<string> seen;
    for (const auto& item : items) {
        if (!item.is_string()) return false;
        auto word = item.get<string>();
        if (word.empty() || word.size()>max || !valid_text(word) || !seen.insert(word).second) return false;
        if (string(k)=="extensions" && word.find_first_of(" ./\\")!=string::npos) return false;
    }
    return true;
}

bool valid_filter(const Json& f) {
    if (!fields(f,{"name","kind","extensions","tags","favorite","modified_from","modified_before",
                   "bytes_min","bytes_max","include_hidden"})) return false;
    if (f.contains("include_hidden") && !f.at("include_hidden").is_boolean()) return false;
    if (f.contains("kind") && str(f,"kind")!="folder" && str(f,"kind")!="file") return false;
    if (f.contains("favorite") && !f.at("favorite").is_boolean()) return false;
    if (f.contains("name")) {
        auto name = str(f,"name");
        if (name.empty() || name.size()>255 || !valid_text(name)) return false;
    }
    if (str(f,"kind")=="folder" && (f.contains("extensions") || f.contains("bytes_min") ||
                                   f.contains("bytes_max"))) return false;
    return word_list(f,"extensions",12,20) && word_list(f,"tags",8,40) &&
        number(f,"bytes_min",0)>=0 && number(f,"bytes_min",0)<=number(f,"bytes_max",INT64_MAX) &&
        number(f,"modified_from",0)>=0 && number(f,"modified_from",0)<number(f,"modified_before",INT64_MAX);
}

// Filter before sorting/paging. In particular a zero-hit recursive search
// must not prepare a node and a tag statement for every file on the volume.
// Only fixed SQL fragments are composed here. Text never becomes a pattern.
void where(string& sql, const Json& f, Json& values) {
    auto add=[&](const string& condition, const Json& value) {
        sql+=" AND "+condition;
        values.push_back(value);
    };
    if (f.contains("kind")) add("dir=?",int(str(f,"kind")=="folder"));
    if (f.contains("favorite")) add("favorite=?",int(f.at("favorite").get<bool>()));
    if (f.contains("name")) add("instr(lower(name),lower(?))>0",f.at("name"));
    if (f.contains("modified_from")) add("modified>=?",f.at("modified_from"));
    if (f.contains("modified_before")) add("modified<?",f.at("modified_before"));
    if (f.contains("bytes_min") || f.contains("bytes_max") || f.contains("extensions"))
        sql+=" AND dir=0";
    if (f.contains("bytes_min")) add("size>=?",f.at("bytes_min"));
    if (f.contains("bytes_max")) add("size<=?",f.at("bytes_max"));
    if (f.contains("extensions")) {
        sql+=" AND (";
        bool first=true;
        for (const auto& ext : f.at("extensions")) {
            if (!first) sql+=" OR ";
            first=false;
            // A lone .ext is a dotfile. Require one character before the dot.
            sql+="(length(name)>length(?) AND lower(substr(name,-length(?)))=lower(?))";
            auto suffix="."+ext.get<string>();
            for (int i=0;i<3;++i) values.push_back(suffix);
        }
        sql+=")";
    }
    if (f.contains("tags")) for (const auto& tag : f.at("tags"))
        add("EXISTS(SELECT 1 FROM tags WHERE node=nodes.id AND tag=?)",tag);
}

bool get_tags(sqlite3* db, const string& id, Json& tags) {
    Statement query(db,"SELECT tag FROM tags WHERE node=? ORDER BY tag");
    query.put(1,id);
    tags = Json::array();
    int result;
    while ((result=query.step())==SQLITE_ROW) tags.push_back(query.text(0));
    return result==SQLITE_DONE;
}
} // namespace

Json FileStore::query(const Json& q) {
    string op=str(q,"op"), id;
    Node node;
    Json result=ok();
    auto seq=sequence();
    if (seq<1) return fail("storage_io");
    result["seq"]=seq;
    if (op=="changes.resume") {
        auto since=number(q,"since");
        if (!fields(q,{"op","since"}) || since<0 || since>seq) return fail("invalid");
        result["refresh"]=since!=seq;
        return result;
    }
    if (op=="root.get") {
        if (!fields(q,{"op"})) return fail("invalid");
        id=root_id;
    } else if (op=="folder.resolve") {
        if (!fields(q,{"op","folder_ref","segments"}) || !q.contains("segments") ||
            !q.at("segments").is_array() || q.at("segments").empty() || q.at("segments").size()>24)
            return fail("invalid");
        id=str(q,"folder_ref");
        if (!live(id,node) || !node.dir) return fail("not_found");
        for (auto& segment : q.at("segments")) {
            if (!segment.is_string() || !valid_name(segment.get<string>())) return fail("invalid_name");
            if (!child(id,segment.get<string>(),id)) return fail("not_found");
        }
    } else {
        if (!fields(q,{"op","node_ref"})) return fail("invalid");
        id=str(q,"node_ref");
    }
    Json path;
    if (!live(id,node,nullptr,&path)) return fail("not_found");
    if (op=="folder.resolve" && !node.dir) return fail("not_folder");
    auto row=node.describe();
    if (!get_tags(db,id,row["tags"])) return fail("storage_io");
    result["node"]=std::move(row);
    if (op=="folder.ancestors" || op=="folder.resolve") result["path"]=std::move(path);
    return result;
}

Json FileStore::page(const Json& request) {
    auto q = request;
    const auto op=str(q,"op");
    const bool history=op=="version.list", trash=op=="trash.list", search=op=="query.search";
    auto seq=sequence();
    if (seq<1) return fail("storage_io");
    Number offset=0,selected=-1;
    bool previous=false;
    string anchor;
    if (q.contains("anchor_ref")) {
        anchor=str(q,"anchor_ref");
        if (history || trash || q.contains("cursor") || !key(anchor)) return fail("invalid");
        q.erase("anchor_ref");
    }
    if (q.contains("cursor")) {
        auto pos=pages.find(str(q,"cursor"));
        q.erase("cursor");
        if (pos==pages.end() || pos->second.seq!=seq || pos->second.query!=q)
            return fail("stale_cursor");
        offset=pos->second.offset;
        previous=pos->second.previous;
    }
    auto limit=number(q,"limit",24);
    if (limit<1 || limit>50) return fail("invalid_limit");
    string sql, target;
    Json values=Json::array();
    auto parameters=[&](Statement& statement){
        int index=1;
        if (!trash) statement.put(index++,target);
        for (const auto& value : values) {
            if (value.is_string()) statement.put(index++,value.get<string>());
            else statement.put(index++,value.get<Number>());
        }
        return index;
    };
    Node base;
    if (history) {
        if (!fields(q,{"op","node_ref","limit"})) return fail("invalid");
        target=str(q,"node_ref");
        if (!live(target,base) || base.dir) return fail("not_found");
        sql="SELECT id,rev,size,created FROM versions WHERE node=?1";
        if (home) sql+=" UNION ALL SELECT h.external,n.content,n.size,n.modified FROM nodes n"
                       " JOIN home_links h ON n.id=h.id WHERE n.id=?1 AND h.external<>''";
        sql+=" ORDER BY rev DESC";
    } else if (trash) {
        if (!fields(q,{"op","limit"})) return fail("invalid");
        sql="SELECT id FROM nodes WHERE trashed>0 ORDER BY trashed DESC,id";
    } else {
        if (!fields(q,{"op","folder_ref","filter","sort","order","scope","limit"})) return fail("invalid");
        target=str(q,"folder_ref");
        if (!live(target,base) || !base.dir) return fail("not_found");
        if (home && home->blocked(target)) return fail("denied");
        const auto filter=q.contains("filter") ? q.at("filter") : Json::object();
        if (!valid_filter(filter) || (search && filter.empty())) return fail("invalid_filter");
        auto scope=str(q,"scope");
        if ((search && scope!="here" && scope!="subtree") || (!search && q.contains("scope")))
            return fail("invalid_scope");
        auto sort=q.contains("sort") ? str(q,"sort") : "name";
        auto order=q.contains("order") ? str(q,"order") : "asc";
        if (order!="asc" && order!="desc") return fail("invalid_order");
        if (sort=="type") sort="dir";
        else if (sort!="name" && sort!="size" && sort!="modified") return fail("invalid_sort");
        // "trashed" is a non-null integer (zero or a deletion timestamp).
        // Keep that test off the trash_time equality index. Otherwise SQLite
        // can rescan every live node for each parent in the recursive step
        // instead of looking up its children by the (parent,name) index.
        string from=" FROM nodes WHERE parent=? AND NOT trashed";
        // Filter before paging and prune entire dot-directories in a deep
        // search. Legacy service callers can still enumerate every entry.
        const bool hidden=filter.value("include_hidden",true);
        if (!hidden) from+=" AND substr(name,1,1)<>'.'";
        if (scope=="subtree") {
            sql="WITH RECURSIVE tree(id) AS (SELECT id"+from+
                " UNION SELECT n.id FROM nodes n JOIN tree t ON n.parent=t.id WHERE NOT n.trashed";
            if (!hidden) sql+=" AND substr(n.name,1,1)<>'.'";
            if (home) sql+=" AND t.id NOT IN (SELECT id FROM temp.unreadable)";
            sql+=") ";
            from=" FROM nodes WHERE id IN (SELECT id FROM tree)";
        }
        where(from,filter,values);
        const string ordering=" ORDER BY "+sort+" "+order+", id";
        if (!anchor.empty()) {
            // Resolve the stable key *inside* the requested scope and filters.
            // A deleted, filtered or unrelated key falls back to the first
            // page of this same query. Never replay cursors across revisions.
            auto rank=sql+"SELECT pos FROM (SELECT id,row_number() OVER ("+ordering+
                      ")-1 AS pos"+from+") WHERE id=?";
            Statement position(db,rank.c_str());
            int state=position.put(parameters(position),anchor).step();
            if (state==SQLITE_ROW) {
                selected=position.num(0);
                offset=selected/limit*limit;
            } else if (state!=SQLITE_DONE) return fail(sql_error(db));
        }
        sql+="SELECT id"+from+ordering;
    }
    sql+=" LIMIT ? OFFSET ?";
    Statement entries(db,sql.c_str());
    int index=parameters(entries);
    const auto take=previous?std::min(offset,limit):limit+1;
    if (previous) offset-=take;
    entries.put(index,take).put(index+1,offset);
    Json rows=Json::array();
    size_t wire=0;
    std::vector<size_t> costs;
    auto trim=[&](){
        wire-=costs.front();
        costs.erase(costs.begin());
        rows.erase(rows.begin());
        ++offset;
    };
    int state;
    while ((state=entries.step())==SQLITE_ROW) {
        if (rows.size()>=size_t(limit)) break;
        Json row;
        if (history) {
            row={{"version_ref",entries.text(0)},{"content_rev",entries.num(1)},
                 {"bytes",entries.num(2)},{"created",entries.num(3)}};
        } else {
            Node n;
            if (!fetch(entries.text(0),n)) return fail("corrupt");
            Json tags;
            if (!get_tags(db,n.id,tags)) return fail("storage_io");
            row=n.describe();
            row["tags"]=std::move(tags);
        }
        size_t cost=row.dump(-1,' ',true).size()+1;
        // Heavy tags or UTF-8 escapes may shorten a page. On a previous
        // page keep its trailing rows, on seek keep the anchor in range.
        if (cost>48*1024) return fail("reply_limit");
        while (wire+cost>48*1024 && (previous || offset+Number(rows.size())<=selected))
            trim();
        if (wire+cost>48*1024) break;
        wire+=cost;
        costs.push_back(cost);
        rows.push_back(std::move(row));
    }
    if (state!=SQLITE_ROW && state!=SQLITE_DONE) return fail(sql_error(db));
    const bool more=previous || state==SQLITE_ROW;
    Json result={{"status","ok"},{"seq",seq},{"items",std::move(rows)},{"more",more}};
    const bool canBack=!history && !trash && offset>0;
    if (!history && !trash) result["offset"]=offset;
    // Reserve both tokens before insertion to avoid immediately evicting
    // a newly issued sibling cursor on a full cache.
    while (pages.size()+more+canBack>64) {
        auto oldest=std::min_element(pages.begin(),pages.end(),[](const auto& a,const auto& b){
            return a.second.expires<b.second.expires;
        });
        pages.erase(oldest);
    }
    auto issue=[&](const char* field,Number boundary,bool back){
        auto cursor=token();
        if (cursor.empty() || !pages.emplace(cursor,Page{q,seq,boundary,monotonic()+120,back}).second)
            return false;
        result[field]=cursor;
        return true;
    };
    if (more && !issue("cursor",offset+Number(result.at("items").size()),false))
        return fail("unavailable");
    if (canBack && !issue("previous_cursor",offset,true)) return fail("unavailable");
    return result;
}
} // namespace aios::files
