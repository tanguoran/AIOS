#pragma once
#include "service_types.hpp"
#include <map>
#include <set>

namespace canvas::web {
// Shown properties, bound editor routes and actual operations are distinct.
// Contacts in particular never send unbound properties to an isolated view.
using std::string;
struct ServicePort {const char* property;const char* editor="";};
inline constexpr ServicePort ports[]={
    {"event.label","event.label"},{"event.start"},{"event.end"},{"event.zone"},{"event.repeat"},
    {"event.all_day"},{"event.lead_minutes"},{"event.until"},
    {"reminder.label","reminder.label"},{"reminder.at"},{"reminder.zone"},{"reminder.done","reminder.set"},
    {"reminder.overdue"},{"reminder.repeat"},{"reminder.until"},{"reminder.all_day"},{"reminder.completed_through"},
    {"alarm.label","alarm.label"},{"alarm.at"},{"alarm.zone"},{"alarm.repeat"},
    {"alarm.enabled","alarm.set"},{"alarm.until"},
    {"stopwatch.elapsed_ms"},{"stopwatch.running"},{"stopwatch.state"},{"stopwatch.lap_count"},
    {"stopwatch.laps_ms"},{"stopwatch.lap_durations_ms"},
    {"contact.name","contact.name"},{"contact.phone","contact.phone"},{"contact.email","contact.email"},
    {"contact.organization","contact.organization"},{"contact.address","contact.address"},{"contact.birthday"},
    {"journal.date"},{"journal.body","journal.set"},{"document.body","document.set"},
    {"calculator.expression","calculator.set"},{"calculator.result"},{"calculator.error"},{"drawing.surface"}
};
inline constexpr const char* watchButtons[]={"stopwatch.start","stopwatch.pause","stopwatch.reset","stopwatch.lap"};
inline bool watchButton(const string& action){
    return std::find(std::begin(watchButtons),std::end(watchButtons),action)!=std::end(watchButtons);
}
inline const ServicePort* serviceProperty(const string& property){
    for(const auto& p:ports)if(property==p.property)return &p;
    return nullptr;
}
inline const ServicePort* serviceEditor(const string& action){
    if(!action.empty())for(const auto& p:ports)if(action==p.editor)return &p;
    return nullptr;
}
inline bool recordKind(const string& kind){
    for(const auto& p:ports)if(string(p.property).rfind(kind+".",0)==0)return true;
    return false;
}
// Selection and brush style are ephemeral editor state. Only actual
// strokes and history gestures may enter the Core action channel.
inline constexpr const char* drawingButtons[]={
    "drawing.pen","drawing.eraser","drawing.color","drawing.width","drawing.undo","drawing.redo","drawing.clear"
};
inline bool drawingButton(const string& action){
    return std::find(std::begin(drawingButtons),std::end(drawingButtons),action)!=std::end(drawingButtons);
}
inline bool serviceRoute(const string& action){
    return watchButton(action)||serviceEditor(action)||action=="calculator.press"||
           drawingButton(action)||action=="drawing.stroke";
}
struct ServiceBindings {
    std::set<string> zones;
    std::map<string,std::set<string>> reads;
    std::map<string,std::set<string>> keypads;
    bool device=false;
};
} // namespace canvas::web
