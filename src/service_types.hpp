#pragma once
// The type catalog and write surface are shared by the model adapter and
// the offline desktop. Each operation still has its own L4 argument checks.
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace aios::personal {
inline constexpr const char* kinds[]={"memo","check","timer","counter","event","reminder","alarm",
                                      "stopwatch","contact","journal","document","calculator","drawing"};
inline constexpr const char* actions[]={
    "memo.set","memo.append","check.set","check.rename","timer.set","timer.start","timer.pause","timer.reset",
    "counter.increment","counter.decrement","counter.reset","event.update","reminder.update","reminder.set",
    "alarm.update","alarm.set","stopwatch.start","stopwatch.pause","stopwatch.reset","stopwatch.lap",
    "contact.update","journal.set","journal.append","document.set","document.append","calculator.set","calculator.press",
    "notice.dismiss","notice.snooze"
};
// Canonical labels are independent of the key's glyph or position.
inline constexpr const char* calculatorKeys[]={
    "0","1","2","3","4","5","6","7","8","9",".","+","-","*","/","^","%","(",")","=",
    "clear","backspace","sign","sqrt","square","pi","sin","cos","tan","ln","log"
};
inline bool calculatorKey(std::string_view key){
    return std::find(std::begin(calculatorKeys),std::end(calculatorKeys),key)!=std::end(calculatorKeys);
}
inline bool knownKind(std::string_view name){
    return std::find(std::begin(kinds),std::end(kinds),name)!=std::end(kinds);
}
inline bool knownAction(std::string_view name){
    return std::find(std::begin(actions),std::end(actions),name)!=std::end(actions);
}
inline bool scheduled(std::string_view name){return name=="event"||name=="alarm"||name=="reminder";}
inline std::string group(const std::string& kind){return kind=="stopwatch"?"stopwatches":kind+"s";}
struct Schedule {
    std::string kind,label,start,end,zone="Asia/Tokyo",repeat="once",until,fold;
    int lead=-1;
    bool allDay=false,enabled=true,done=false;
};
struct Contact {std::string name,phone,email,organization,address,birthday;};
struct Journal {std::string date,body;};
struct Document {std::string body;};
struct Stopwatch {bool running;};
struct Calculator {std::string expression;};
// Only an empty sheet can be created through the agent. Input, history and
// ink pages are local to the object service and the bound drawing editor.
struct Drawing {};
inline constexpr const char* drawingEdits[]={"drawing.stroke","drawing.undo","drawing.redo","drawing.clear"};
inline bool drawingEdit(std::string_view name){
    return std::find(std::begin(drawingEdits),std::end(drawingEdits),name)!=std::end(drawingEdits);
}
} // namespace aios::personal
