#pragma once

#include "inference.hpp"
#include "ai_limits.hpp"

#include <algorithm>
#include <set>
#include <string_view>

namespace ai {

// Owned exclusively by the event loop. Record tool classes, never arguments,
// provider call IDs, credentials or object handles. One instance per turn.
struct TurnRecovery {
    std::set<std::string> used;
    bool resumed = false;
    bool verify = false;
    bool canvasProposal = false;
    bool inspectCorrection = false, inspectCorrected = false;
    std::string catalogIssue;
    bool dismissCorrection = false;
    std::string dismissIssue;
    bool textRecovery = false;
    bool textBlocked = false;
    bool revisionPending = false, revisionReminder = false;
    unsigned preflights = 0, feedbackRounds = 0;
    unsigned applies = 0, commits = 0;
    std::string issue = "none";
    std::string lastApply = "none";
    std::string firstApply = "none";

    bool hasFinalReceipt(const Request& req) const {
        return commits || (applies && req.tools.empty());
    }

    void receipt(const std::string& tag, const std::string& status) {
        used.insert(tag);
        if (tag != "canvas_arrange" && tag != "canvas_apply" && tag != "canvas_dismiss" && tag != "canvas_layout" &&
            tag != "canvas_window" && tag != "canvas_web_apply" && tag != "system_object_apply" &&
            tag != "system_settings_show" && tag != "terminal_style" && tag != "linux_app" && tag != "dock_card") return;
        if(!applies)firstApply=status;
        ++applies;
        lastApply = status;
        if (status == "committed") ++commits;
    }

    // Permission, cancellation, uncertain transport and stale scene failures
    // never confer a new write. An invalid alias can only be corrected within
    // the unchanged, already selected set of roots.
    bool mayRevise(const Json& reply) const {
        if(commits||resumed||applies>=maxCanvasAttempts||lastApply!="rejected")return false;
        const auto error=reply.value("error",std::string{});
        return error=="invalid_request"||error=="quality_check"||error=="inspect_first"||
            error=="invalid_or_stale_target"||error=="layout_unsatisfied"||error=="limit_exceeded"||
            error=="unsupported_version"||error=="unsupported_feature"||error=="type_mismatch"||
            error=="slot_mismatch"||error=="missing_dependency"||error=="stale_slot";
    }

    static bool repairable(const Result& r) {
        // No retries for revocation, HTTP failures, provider refusals, probes,
        // transport errors of unknown outcome or arbitrary backend errors.
        if (r.error != "protocol" || r.status != 200) return false;
        constexpr std::string_view codes[] = {
            "missing_done", "missing_finish", "truncated_event", "finish_length",
            "empty_content", "event_json", "args_limit", "batch_limit",
            "args_json", "tool_markup", "tool_meta", "tool_id", "tool_count"
        };
        for (auto code : codes) if (r.detail == code) return true;
        return false;
    }

    void restrictTools(Request& req) const {
        auto& list = req.tools;
        for (auto it = list.begin(); it != list.end();) {
            const auto& name = it->at("function").at("name").get_ref<const std::string&>();
            if (commits || name == "system_status" || used.count(name)) it = list.erase(it);
            else ++it;
        }
    }

    void resume(Request& req, bool malformedCanvas=false) {
        resumed = true;
        restrictTools(req);
        // A private JSON proposal is a different encoding of the one
        // remaining capability. Never reopen a used or withdrawn tool.
        if(malformedCanvas&&!applies&&used.count("canvas_inspect")){
            for(const auto& entry:req.tools)if(entry.at("function").at("name")=="canvas_apply"){
                auto allowed=Json::array({entry});
                req.tools=std::move(allowed);
                canvasProposal=true;
                break;
            }
        }
        // Retain successful tool messages in order. Never append a partial
        // response or repeat the user question as a fresh instruction.
        auto& system = req.messages.at(0).at("content").get_ref<std::string&>();
        system += "\n[AIOS recovery] Continue from existing tool receipts. Never repeat a call. "
                  "Use only remaining tools at most once each. Keep any new arguments compact. "
                  "If no tools remain, answer briefly in plain text. No tool markup.";
    }

    bool allows(const Request& req, const Json& calls) const {
        if (!resumed) return true;
        // Reject the entire batch before dispatch, even with new IDs, different
        // arguments or a previously executed tool hidden after a valid call.
        std::set<std::string> seen;
        for (const auto& item : calls) {
            const auto& name = item.at("function").at("name").get_ref<const std::string&>();
            // The dispatcher validates these parallel fragments as one
            // atomic operation. A previously attempted group stays spent.
            const bool grouped=name=="canvas_dismiss"||name=="canvas_apply"||name=="canvas_web_apply";
            if (commits || used.count(name) || (!grouped&&!seen.insert(name).second) ||
                std::none_of(req.tools.begin(), req.tools.end(), [&](const Json& tool) {
                    return tool.at("function").at("name") == name;
                })) return false;
        }
        return true;
    }
};
} // namespace ai
