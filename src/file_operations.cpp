#include "file_store.hpp"
#include "file_home.hpp"
#include <set>

namespace aios::files {
namespace {
constexpr const char* actions_allowed[] = {
    "mkdir", "create_text", "save_text", "rename", "move", "copy", "tag", "favorite",
    "trash", "restore", "restore_version"
};
bool allowed(const string& op) {
    for (auto* action : actions_allowed) if (op==action) return true;
    return false;
}
} // namespace

Json FileStore::receipt(const string& operation) {
    if (!key(operation)) return fail("invalid_operation");
    Statement q(db,"SELECT outcome FROM operations WHERE operation=?");
    int step=q.put(1,operation).step();
    if (step==SQLITE_ROW) {
        auto result=Json::parse(q.text(0),nullptr,false);
        if (result.is_object() && str(result,"operation_ref")==operation && str(result,"status")=="committed")
            return result;
        return fail("corrupt");
    }
    if (step!=SQLITE_DONE) return fail(sql_error(db));
    for (auto& p : plans) if (p.second.operation==operation)
        return {{"status",p.second.confirmation.empty()?"pending":"awaiting_confirmation"}};
    for (auto& p : streams) if (p.second.operation==operation)
        return {{"status","pending"},{"received",p.second.writer->received}};
    return {{"status","unknown"}};
}

Json FileStore::operations(const Json& request) {
    auto op=str(request,"op");
    if (op=="operation.status" || op=="operation.cancel") {
        auto ref=str(request,"operation_ref");
        if (!fields(request,{"op","operation_ref"}) || !key(ref)) return fail("invalid");
        if (op=="operation.cancel") {
            for (auto it=plans.begin();it!=plans.end();++it) if (it->second.operation==ref) {
                plans.erase(it);
                return {{"status","cancelled"}};
            }
            for (auto it=streams.begin();it!=streams.end();++it) if (it->second.operation==ref) {
                streams.erase(it);
                return {{"status","cancelled"}};
            }
        }
        return receipt(ref);
    }
    if (op=="change.apply") {
        if (!fields(request,{"op","plan_ref","confirmation_ref"})) return fail("invalid");
        auto found=plans.find(str(request,"plan_ref"));
        if (found==plans.end()) return fail("stale_plan");
        auto& plan=found->second;
        if (sequence()!=plan.seq) {
            plans.erase(found);
            return fail("stale_plan");
        }
        if (plan.confirmation.empty() && request.contains("confirmation_ref")) return fail("invalid");
        if (!plan.confirmation.empty() && plan.confirmation!=str(request,"confirmation_ref"))
            return {{"status","awaiting_confirmation"}};
        Plan frozen=std::move(plan);
        plans.erase(found);
        return batch(frozen.actions,frozen.operation,false);
    }
    if (plans.size()>=16) return fail("busy");
    bool confirmation=false;
    Json actions;
    if (op=="trash.purge") {
        if (!fields(request,{"op","node_ref","node_rev"})) return fail("invalid");
        Node n;
        if (!fetch(str(request,"node_ref"),n) || !n.trashed || n.rev!=number(request,"node_rev"))
            return fail("stale_target");
        confirmation=true;
        actions=Json::array({Json{{"op","purge"},{"node_ref",n.id}}});
    } else {
        if (!fields(request,{"op","actions"}) || !request.contains("actions")) return fail("invalid");
        actions=request.at("actions");
        if (!actions.is_array() || actions.empty() || actions.size()>32) return fail("invalid_batch");
        for (auto& action : actions) {
            auto verb=str(action,"op");
            if (!allowed(verb)) return fail("unknown_action");
            if (verb=="trash" || verb=="restore_version") confirmation=true;
        }
    }
    auto plan_id=token(), operation=token(), challenge=confirmation ? token() : "";
    if (plan_id.empty() || operation.empty() || (confirmation && challenge.empty())) return fail("unavailable");
    auto seq=sequence();
    if (seq<1) return fail("storage_io");
    auto result=batch(actions,operation,true);
    if (str(result,"status")!="planned") return result;
    plans.emplace(plan_id, Plan{operation,challenge,seq,monotonic()+120,std::move(actions)});
    result["plan_ref"]=plan_id;
    result["operation_ref"]=operation;
    result["requires_confirmation"]=confirmation;
    // This response is exclusively for the authenticated local display.
    // A model adapter must never receive the challenge or supply it to apply.
    if (confirmation) result["confirmation_ref"]=challenge;
    return result;
}

Json FileStore::batch(const Json& actions, const string& operation, bool preview, BlobWriter* supplied) {
    // Stage all bytes before publishing any catalog changes. Failure between
    // rename and COMMIT leaves only unreferenced blobs, collectible on boot.
    std::vector<std::unique_ptr<BlobWriter>> blobs(actions.size());
    bool published=false;
    bool purge=false;
    if (!preview && home) home->begin(operation);
    auto execute = [&]() -> Json {
        if (!preview) {
            for (size_t i=0; i<actions.size(); ++i) {
                auto& a=actions[i];
                auto op=str(a,"op");
                if (op!="create_text" && op!="save_text") continue;
                BlobWriter* writer=supplied;
                if (!writer) {
                    auto bytes=str(a,"text");
                    blobs[i]=std::make_unique<BlobWriter>(bytes_dir,bytes.size());
                    writer=blobs[i].get();
                    if (writer->fd<0) return fail(file_error());
                    auto err=writer->append(bytes);
                    if (!err.empty()) return fail(err);
                }
                auto err=writer->publish();
                published=published || writer->published;
                if (!err.empty()) return fail(err);
            }
        }
        Transaction tx(db);
        if (!tx.active) return fail(sql_error(db));
        Json results=Json::array();
        Batch state{preview, supplied!=nullptr, {}, {}};
        Number affected=0;
        for (size_t i=0; i<actions.size(); ++i) {
            Json item=Json::object();
            Node old;
            string location,code;
            if (!preview && home) code=home->before(actions[i],old,location);
            if (code.empty()) code=change(actions[i],state,supplied ? supplied : blobs[i].get(),item);
            if (!preview && home && code.empty()) code=home->after(actions[i],old,location,item);
            if (!code.empty()) {
                auto denied=fail(code);
                denied["index"]=i;
                Node current;
                if (code=="stale_content" && live(str(actions[i],"node_ref"),current))
                    denied["current_rev"]=current.content;
                return denied;
            }
            if (item.contains("purged")) purge=true;
            affected+=number(item,"affected",1);
            results.push_back(std::move(item));
        }
        if (preview) return {{"status","planned"},{"count",actions.size()},{"affected",affected}};
        if (!run(db,"UPDATE volume SET seq=seq+1 WHERE singleton=1") || sqlite3_changes(db)!=1)
            return fail(sql_error(db));
        auto seq=sequence();
        if (seq<1) return fail("storage_io");
        Json result={{"status","committed"},{"seq",seq},{"operation_ref",operation},{"items",std::move(results)}};
        Statement save(db,"INSERT INTO operations(operation,seq,outcome) VALUES(?,?,?)");
        if (!save.put(1,operation).put(2,seq).put(3,result.dump()).done()) return fail(sql_error(db));
        if (!tx.finish()) return {{"status","unknown"},{"operation_ref",operation}};
        return result;
    };
    auto result=execute();
    auto status=str(result,"status");
    if (!preview && home && status!="unknown") {
        auto cleanup=home->finish(status=="committed");
        if (!cleanup.empty()) result["cleanup_pending"]=true;
    }
    if (!preview && (((published || home) && status=="rejected") || (purge && status=="committed"))) {
        // Do not collect on a failed COMMIT with uncertain durability.
        if (!collect()) result["cleanup_pending"]=true;
    }
    return result;
}
} // namespace aios::files
