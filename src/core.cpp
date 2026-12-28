#include "core.hpp"

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

namespace aios {
namespace {

enum class Operation { status, capabilities, subscribe, unsubscribe, put, get, list, personal, settings, desktop, files,
#ifdef AIOS_WEB_CARDS
                       widget_progress,
#endif
#ifdef AIOS_ORBIT
                       web_access,
#endif
                       stats, reboot, poweroff, alarm_get, alarm_set, check_shell,
                       prefab_save, prefab_load };
enum class Access { user, admin, guest, runtime, guest_runtime };

struct Capability {
    std::string_view name;
    Operation op;
    Access access;
};

constexpr Capability registry[] = {
    {"system.objects", Operation::personal, Access::guest_runtime},
    {"system.settings", Operation::settings, Access::guest_runtime},
    {"system.desktop", Operation::desktop, Access::guest_runtime},
    {"system.files", Operation::files, Access::guest_runtime},
#ifdef AIOS_WEB_CARDS
    {"widget.progress", Operation::widget_progress, Access::guest_runtime},
#endif
#ifdef AIOS_ORBIT
    {"web.access", Operation::web_access, Access::guest_runtime},
#endif
    {"system.status",     Operation::status,       Access::user},
    {"capability.list",   Operation::capabilities, Access::user},
    {"event.subscribe",   Operation::subscribe,    Access::user},
    {"event.unsubscribe", Operation::unsubscribe,  Access::user},
    {"object.put",        Operation::put,          Access::user},
    {"object.get",        Operation::get,          Access::user},
    {"object.list",       Operation::list,         Access::user},
    {"admin.stats",       Operation::stats,        Access::admin},
    {"system.reboot",     Operation::reboot,       Access::guest},
    {"system.poweroff",   Operation::poweroff,     Access::guest},
    {"clock.alarm.get",   Operation::alarm_get,    Access::runtime},
    {"clock.alarm.set",   Operation::alarm_set,    Access::runtime},
    {"session.check_shell", Operation::check_shell, Access::guest_runtime},
    {"canvas.prefab.save", Operation::prefab_save, Access::guest_runtime},
    {"canvas.prefab.load", Operation::prefab_load, Access::guest_runtime},
};

const Capability* lookup(std::string_view name) {
    for (const auto& item : registry) {
        if (name == item.name) {
            return &item;
        }
    }
    return nullptr;
}

bool allowed(bool guest, const Session& peer, Access access) {
    const auto uid = peer.uid;
    if (access == Access::guest_runtime) return guest && uid == 1000 && peer.protocol_runtime;
    // Host tests have private fixture storage and no guest device authority.
    if (!guest) {
        return uid == geteuid() && (access == Access::user || access == Access::runtime);
    }
    if (access == Access::runtime) return uid == 1000 && peer.protocol_runtime;
    return uid == 0 || (uid == 1000 && access != Access::admin);
}

bool decimal(std::string_view text, unsigned& number) {
    if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, number);
    return result.ec == std::errc{} && result.ptr == end;
}

bool valid_alarm(std::string_view value) {
    unsigned minute = 0;
    return value.size() >= 3 && (value[0] == '0' || value[0] == '1') && value[1] == ' '
        && decimal(value.substr(2), minute) && minute < 1440;
}

bool guest_shell(pid_t pid) {
    if (!trusted_program(pid, "/usr/bin/aios-shell")) return false;
    // Guest Shell is an init child that has dropped all UID/GID slots.
    const auto path = "/proc/" + std::to_string(pid) + "/status";
    FILE* input = std::fopen(path.c_str(), "r");
    if (!input) return false;
    // The guest's root-to-user transition makes procfs report root ownership
    // for status. An ordinary same-UID invocation of --host lacks this property.
    struct stat info{};
    if (fstat(fileno(input), &info) != 0 || info.st_uid != 0) {
        std::fclose(input);
        return false;
    }
    char line[256];
    bool parent = false, uid = false, gid = false;
    while (std::fgets(line, sizeof(line), input)) {
        const std::string_view field(line);
        if (field == "PPid:\t1\n") parent = true;
        if (field == "Uid:\t1000\t1000\t1000\t1000\n") uid = true;
        if (field == "Gid:\t1000\t1000\t1000\t1000\n") gid = true;
        if (parent && uid && gid) break;
    }
    std::fclose(input);
    return parent && uid && gid;
}

} // namespace

bool trusted_program(pid_t pid, const char* path) {
#ifdef __linux__
    if (pid <= 1) return false;
    struct stat expected{}, actual{};
    const auto proc_exe = "/proc/" + std::to_string(pid) + "/exe";
    return lstat(path, &expected) == 0 && expected.st_uid == 0
        && S_ISREG(expected.st_mode) && !(expected.st_mode & 0022)
        && stat(proc_exe.c_str(), &actual) == 0 && actual.st_dev == expected.st_dev
        && actual.st_ino == expected.st_ino;
#else
    (void)pid;
    (void)path;
    return false;
#endif
}

bool started_by_init() {
#ifdef __linux__
    struct stat init{}, busybox{};
    return geteuid() == 0 && getppid() == 1
        && stat("/proc/1/exe", &init) == 0 && stat("/bin/busybox", &busybox) == 0
        && init.st_dev == busybox.st_dev && init.st_ino == busybox.st_ino;
#else
    return false;
#endif
}

bool Core::signal_init(PowerAction action) {
    if (!guest_ || action == PowerAction::none || !started_by_init()) {
        return false;
    }
    // BusyBox runs the read-only remount *before* terminating services.
    // No transaction is active here, the serialized request has returned.
    personal_.shutdown();
    return kill(1, action == PowerAction::poweroff ? SIGUSR2 : SIGTERM) == 0;
}

Response Core::dispatch(Session& peer, std::string_view line, std::size_t subscribers) {
    const auto separator = line.find(' ');
    if (separator == line.npos || separator == 0) {
        return {"ERR 0 invalid\n"};
    }
    std::int32_t number = 0;
    auto parsed = std::from_chars(line.data(), line.data() + separator, number);
    if (parsed.ec != std::errc{} || parsed.ptr != line.data() + separator || number <= 0) {
        return {"ERR 0 invalid\n"};
    }
    line.remove_prefix(separator + 1);
    const auto split = line.find(' ');
    if (line.empty() || split == 0) {
        return {"ERR 0 invalid\n"};
    }
    const std::string id = std::to_string(number);
    auto error = [&](const std::string& code) -> Response {
        return {"ERR " + id + " " + code + "\n"};
    };
    auto ok = [&](const std::string& payload = "") -> Response {
        return {"OK " + id + (payload.empty() ? "" : " " + payload) + "\n"};
    };

    const auto name = line.substr(0, split);
    for (unsigned char c : name) {
        if (c >= 128) {
            return {"ERR 0 invalid\n"};
        }
    }
    const auto* cap = lookup(name);
    if (!cap) {
        return error("unknown");
    }
    if (!allowed(guest_, peer, cap->access)) {
        return error("denied");
    }
    const bool needs_args = cap->op == Operation::put || cap->op == Operation::get
                         || cap->op == Operation::personal || cap->op == Operation::settings
                         || cap->op == Operation::desktop || cap->op == Operation::files
#ifdef AIOS_WEB_CARDS
                         || cap->op == Operation::widget_progress
#endif
#ifdef AIOS_ORBIT
                         || cap->op == Operation::web_access
#endif
                         || cap->op == Operation::alarm_set || cap->op == Operation::check_shell
                         || cap->op == Operation::prefab_save || cap->op == Operation::prefab_load;
    if (needs_args != (split != line.npos)) {
        return error("invalid");
    }
    const auto args = needs_args ? line.substr(split + 1) : std::string_view{};
    switch (cap->op) {
    case Operation::personal: return ok(personal_.call(peer.uid,args));
    case Operation::settings: return ok(personal_.preferences(peer.uid,args));
    case Operation::desktop: return ok(personal_.desktop(peer.uid,args));
    case Operation::files:
        // Only the authenticated display owner may use the private file worker.
        if (args.empty() || args.size() > 48 * 1024) return error("invalid");
        return {std::string(args), {}, PowerAction::none, id};
#ifdef AIOS_WEB_CARDS
    case Operation::widget_progress: {
        // This IPC is exclusively for the authenticated display owner.
        // WebViews never see a storage key, lease, raw file or this socket.
        auto rest=args;
        auto token=[&](){
            const auto pos=rest.find(' ');
            const auto value=rest.substr(0,pos);
            rest=pos==rest.npos?std::string_view{}:rest.substr(pos+1);
            return value;
        };
        auto validKey=[](std::string_view key){
            return key.size()==24&&key.find_first_not_of("0123456789abcdef")==key.npos;
        };
        auto verb=token();
        if(verb=="list"&&rest.empty()){
            std::string keys;
            auto issue=widgets_.list(peer.uid,keys);
            return issue.empty()?ok(keys):error(issue);
        }
        if(verb=="load"&&validKey(rest)){
            uint64_t revision=0;
            std::string data;
            auto issue=widgets_.get(peer.uid,std::string(rest),data,revision);
            return issue.empty()?ok(data):error(issue);
        }
        unsigned slot=0,version=0;
        if(!decimal(token(),slot)||slot>=std::size(widgetGrants_)||
           !decimal(token(),version)||!version)return error("invalid");
        auto& grant=widgetGrants_[slot];
        if(verb=="bind"){
            if(version<=grant.version||!validKey(rest))return error("stale");
            for(const auto& other:widgetGrants_)if(&other!=&grant&&other.object==rest)return error("conflict");
            grant={version,0,std::string(rest)};
            return ok("bound");
        }
        if(version!=grant.version||grant.object.empty())return error("stale");
        if(verb=="revoke"&&rest.empty()){
            grant.object.clear();
            return ok("revoked");
        }
        unsigned click=0;
        if(verb!="save"||!decimal(token(),click)||click<=grant.consumed||
           !prefab_wire::data(rest))return error("denied");
        grant.consumed=click; // An uncertain write cannot be replayed.
        uint64_t revision=0,readBack=0;
        std::string verified;
        auto issue=widgets_.put(peer.uid,grant.object,std::string(rest),revision);
        if(!issue.empty())return error(issue);
        issue=widgets_.get(peer.uid,grant.object,verified,readBack);
        if(!issue.empty()||verified!=rest||readBack!=revision)return error("unconfirmed");
        return ok("saved");
    }
#endif
#ifdef AIOS_ORBIT
    case Operation::web_access: {
        // The isolated single-tab profile belongs to this boot and runtime.
        // The Core never accepts an address, a callback, or a frame here.
        FILE* file = std::fopen("/run/orbit-pids/mode", "r");
        if (!file) return error("unavailable");
        int selected = fgetc(file);
        std::fclose(file);
        if ((selected != 'A' && selected != 'B') || args.size()<3 ||
            args[0] != selected || args[1]!=' ') return error("denied");
        auto action=args.substr(2);
        if(action=="discover")return ok(selected=='A'?"controls":"prefab");
        // A single pending user request can authorize one public navigation.
        // Both serials originate in the authenticated runtime, never the model.
        if(action.substr(0,8)=="reserve "){
            unsigned turn=0;
            if(!decimal(action.substr(8),turn)||turn<=webTurn_)return error("stale");
            FILE* profile=std::fopen("/run/orbit-pids/public","r");
            if(!profile)return error("denied");
            const bool enabled=fgetc(profile)==selected && fgetc(profile)==EOF;
            std::fclose(profile);
            if(!enabled)return error("denied");
            webGrant_=webTurn_=turn;
            return ok("reserved");
        }
        if(action.substr(0,7)=="revoke "){
            unsigned turn=0;
            if(!decimal(action.substr(7),turn)||turn!=webTurn_)return error("stale");
            webGrant_=0;
            return ok("revoked");
        }
        if(action=="relayout")return webBound_?ok("bound"):error("denied");
        if(action=="bind") {
            if(webBound_)return error("bound");
            webBound_=true;
            return ok("bound");
        }
        auto space=action.find(' ');
        unsigned serial=0;
        if(!webBound_||space==action.npos||!decimal(action.substr(0,space),serial)||
            serial<=webAction_||!serial)return error("stale");
        auto op=action.substr(space+1);
        if(op.substr(0,5)=="open "){
            unsigned turn=0;
            if(!webGrant_||!decimal(op.substr(5),turn)||turn!=webGrant_)return error("denied");
        }else if(op!="navigate"&&op!="back"&&op!="forward"&&op!="reload"&&op!="stop")
            return error("denied");
        webGrant_=0;
        webAction_=serial;
        return ok("allowed");
    }
#endif
    case Operation::status:
    case Operation::stats:
        return ok("pid=" + std::to_string(getpid())
            + " uid=" + std::to_string(peer.uid)
            + " subscribers=" + std::to_string(subscribers)
            + " storage=" + (store_.ready() ? "ready" : "unavailable"));
    case Operation::capabilities: {
        std::string names;
        for (const auto& item : registry) {
            if (item.access == Access::runtime && !peer.protocol_runtime) continue;
            if (item.access == Access::guest_runtime && !allowed(guest_, peer, item.access)) continue;
            if (!names.empty()) {
                names += ' ';
            }
            names += item.name;
        }
        return ok(names);
    }
    case Operation::subscribe:
    case Operation::unsubscribe:
        peer.subscribed = cap->op == Operation::subscribe;
        return ok();
    case Operation::check_shell: {
        unsigned pid = 0;
        if (!decimal(args, pid) || pid <= 1 || pid > unsigned(std::numeric_limits<pid_t>::max()))
            return error("invalid");
        return guest_shell(static_cast<pid_t>(pid)) ? ok() : error("denied");
    }
    case Operation::prefab_save:
    case Operation::prefab_load: {
        const bool save = cap->op == Operation::prefab_save;
        const auto space = args.find(' ');
        if (save != (space != args.npos) || !prefab_wire::name(args.substr(0, space))) return error("invalid");
        const std::string key(args.substr(0, space));
        std::uint64_t revision = 0;
        if (save) {
            const auto data = args.substr(space + 1);
            if (!prefab_wire::data(data)) return error("invalid");
            auto code = prefabs_.put(peer.uid, key, std::string(data), revision);
            return code.empty() ? ok() : error(code);
        }
        std::string data;
        auto code = prefabs_.get(peer.uid, key, data, revision);
        return code.empty() ? ok(data) : error(code);
    }
    case Operation::alarm_get:
    case Operation::alarm_set: {
        const bool write = cap->op == Operation::alarm_set;
        unsigned expected = 0;
        if (write) {
            const auto space = args.find(' ');
            if (space == args.npos || !decimal(args.substr(0, space), expected)
                || !valid_alarm(args.substr(space + 1))) return error("invalid");
        }
        // The serialized dispatcher and exclusive Store lock keep the version
        // check and durable write together. A read never creates a record.
        std::string value;
        std::uint64_t revision = 0;
        auto code = alarms_.get(peer.uid, "weekday", value, revision);
        if (code == "not_found") {
            value = "0 420";
        } else if (!code.empty()) {
            return error(code);
        } else if (!valid_alarm(value)) {
            return error("corrupt");
        }
        constexpr auto max_rev = std::numeric_limits<unsigned>::max();
        if (revision > max_rev) return error("limit");
        if (write) {
            if (revision != expected) return error("conflict");
            if (revision == max_rev) return error("limit");
            value = args.substr(args.find(' ') + 1);
            code = alarms_.put(peer.uid, "weekday", value, revision);
            if (!code.empty()) return error(code);
        }
        return ok(std::to_string(revision) + " " + value);
    }
    case Operation::put: {
        const auto space = args.find(' ');
        if (space == args.npos || space == 0 || space + 1 == args.size()) {
            return error("invalid");
        }
        const std::string key(args.substr(0, space));
        if (key == "clock.alarm") return error("denied");
        const std::string value(args.substr(space + 1));
        std::uint64_t revision = 0;
        auto code = store_.put(peer.uid, key, value, revision);
        if (!code.empty()) {
            return error(code);
        }
        // Publish only after the storage layer has acknowledged the commit.
        const auto change = key + " " + std::to_string(revision);
        Response result = ok(change);
        result.event = "EVENT " + id + " object.changed " + change + "\n";
        return result;
    }
    case Operation::get: {
        const std::string key(args);
        std::string value;
        std::uint64_t revision = 0;
        auto code = store_.get(peer.uid, key, value, revision);
        return code.empty() ? ok(key + " " + std::to_string(revision) + " " + value)
                            : error(code);
    }
    case Operation::list: {
        std::string keys;
        auto code = store_.list(peer.uid, keys);
        return code.empty() ? ok(keys) : error(code);
    }
    case Operation::reboot:
    case Operation::poweroff: {
        if (!started_by_init()) {
            return error("denied");
        }
        Response result = ok();
        result.power = cap->op == Operation::reboot ? PowerAction::reboot : PowerAction::poweroff;
        return result;
    }
    }
    return error("unknown");
}

} // namespace aios
