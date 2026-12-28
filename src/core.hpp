#pragma once

#include "store.hpp"
#include "personal_store.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <sys/types.h>

namespace aios {

bool started_by_init();
bool trusted_program(pid_t pid, const char* path);

struct Session {
    uid_t uid = 0;
    bool subscribed = false;
    bool protocol_runtime = false;
};

enum class PowerAction { none, reboot, poweroff };

struct Response {
    std::string reply;
    std::string event{};
    PowerAction power = PowerAction::none;
    // Nonempty only for a verified file call. reply then holds its input.
    std::string file_call{};
};

class Core {
public:
    Core(bool guest, const std::string& directory)
        : guest_(guest), store_(directory),
          alarms_(store_.ready() ? directory + "/alarms" : ""),
          prefabs_(store_.ready() ? directory + "/prefabs" : "", Store::Kind::prefab)
#ifdef AIOS_WEB_CARDS
          , widgets_(store_.ready() ? directory + "/widgets" : "", Store::Kind::widget)
          , personal_(store_.ready() ? directory : "", &widgets_)
#else
          , personal_(store_.ready() ? directory : "")
#endif
          {}

    bool guest() const { return guest_; }
    void tick(){personal_.tick();}
    Response dispatch(Session& peer, std::string_view line, std::size_t subscribers);
    bool signal_init(PowerAction action);

private:
    const bool guest_;
    Store store_;
    Store alarms_;
    Store prefabs_;
#ifdef AIOS_WEB_CARDS
    Store widgets_;
    struct WidgetGrant {
        unsigned version=0, consumed=0;
        std::string object;
    } widgetGrants_[10];
#endif
    PersonalStore personal_;
#ifdef AIOS_ORBIT
    unsigned webAction_ = 0;
    unsigned webTurn_ = 0, webGrant_ = 0;
    bool webBound_ = false;
#endif
};

} // namespace aios
