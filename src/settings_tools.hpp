#pragma once
#include "capability_registry.hpp"
#include "system_settings.hpp"

namespace ai {
inline constexpr auto settingsGuide=
    "\nSystem settings are native trusted controls. For requests to turn on/off, switch, open, or adjust "
    "an AIOS setting call system_settings_show alone. A single setting gets a compact one-row switch. "
    "Example: enable dark mode -> items=[\"dark_mode\"]. For Wi-Fi show items=[\"wifi\"], even if absent. "
    "Use web_search for search permission and read_aloud for automatic speech. Omit items for the full settings card. Do not draw substitute controls or give "
    "instructions instead of showing the real card. Only the user can change a setting. For a status "
    "question use system_settings_read. To close or change the settings card use system_settings_show.";

// No model tool, card binding or session item confers a write to preferences.
inline Json settingsCapabilities(){
    auto allowed=Json::array();
    for(const auto& item:aios::settings::catalog)allowed.push_back(item.key);
    Json fields={{"type","array"},{"items",{{"type","string"},{"enum",allowed}}},
        {"minItems",1},{"maxItems",allowed.size()},{"uniqueItems",true}};
    auto show=objectSchema({{"items",fields},
        {"action",{{"type","string"},{"enum",{"show","close","move"}}}},
        {"at",{{"type","array"},{"items",{{"type","integer"},{"minimum",0}}},{"minItems",2},{"maxItems",2}}}});
    return Json::array({
        CapabilityRegistry::descriptor("system_settings_read",
            "Read selected current AIOS switches and guest network availability. Omit items for all. "
            "Wi-Fi means adapter presence. Network means guest link with an address, not Internet reachability.",
            objectSchema({{"items",fields}})),
        CapabilityRegistry::descriptor("system_settings_show",
            "Present the actual Settings card with just these items in order (wifi includes network). "
            "Default action show. Omit items for all. Use close to hide it, move with at=[x,y] VU to "
            "move the current one. This never changes system values. Use only this tool in the batch.",std::move(show))
    });
}
} // namespace ai
