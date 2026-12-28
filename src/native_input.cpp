#include "native_input.hpp"

#include <algorithm>
#include <cstdlib>

namespace canvas::native {
namespace {
// Stable Linux evdev codes shared by the guest and native host tests.
enum Key {
    Escape=1, Backspace=14, Tab=15, Enter=28, A=30, Space=57, F6=64,
    NumEnter=96, Home=102, Left=105, Right=106, End=107, Delete=111
};
enum Modifier { Shift=1, Ctrl=2, Alt=4, Repeat=8 };

using canvas::input::printable;
using canvas::input::next;
size_t indexAt(const Editor& e, int x) {
    if (e.stops.size()==e.draft.size()+1) {
        for (size_t i=0, j; i<e.draft.size(); i=j) {
            j=next(e.draft,i);
            if (x<(int64_t(e.stops[i])+e.stops[j])/2) return i;
        }
    }
    return e.draft.size();
}
bool surface(const View& view, const Id& id) {
    const auto* item=view.find(id);
    return item && item->role==Role::Surface;
}
bool available(const View& view, const Item& item) {
    if (!item.enabled || item.id.empty() || item.box.w<=0 || item.box.h<=0) return false;
    if (item.role==Role::Input) return view.editors.count(item.id);
    return item.role==Role::Button || item.role==Role::Surface;
}
Id source(const Item* item) {
    if (!item) return {};
    if (item->role==Role::Input) return item->id;
    return item->role==Role::Button ? item->source : Id{};
}
Id hit(const View& view, int x, int y) {
    for (auto it=view.items.rbegin(); it!=view.items.rend(); ++it) {
        if (it->id.empty() || !it->box.contains(x,y)) continue;
        if (it->role==Role::Surface) return it->enabled ? it->id : Id{};
        if (it->role!=Role::Button && it->role!=Role::Input) continue;
        if (it->skin!=Skin::Styled) return it->id;
        const Rect b=it->box;
        const int r=it->style.radius(b);
        const double dx=std::max(0.,r-.5-std::min(x-b.x,b.x+b.w-1-x));
        const double dy=std::max(0.,r-.5-std::min(y-b.y,b.y+b.h-1-y));
        if (dx*dx+dy*dy<=r*r) return it->id;
    }
    return {};
}
Id adjacent(const View& view, bool reverse) {
    std::vector<Id> order;
    for (const auto& item:view.items)
        if (item.role!=Role::Surface && available(view,item)) order.push_back(item.id);
    for (const auto& item:view.items)
        if (item.role==Role::Surface && available(view,item)) order.push_back(item.id);
    if (order.empty()) return {};
    if (reverse) std::reverse(order.begin(),order.end());
    auto it=std::find(order.begin(),order.end(),view.focus);
    return it==order.end() || ++it==order.end() ? order.front() : *it;
}
} // namespace

void Interaction::send(const View& view, Id id, Input event) {
    if (!forward) return;
    const auto* item=view.find(id);
    if (!item || item->role!=Role::Surface) return;
    if (!item->enabled && event.type!=Input::Cancel && !(event.type==Input::Focus && !event.value)) return;
    if (event.type==Input::Move || event.type==Input::Down ||
        event.type==Input::Up || event.type==Input::Wheel) {
        event.x-=item->box.x;
        event.y-=item->box.y;
    }
    forward(id,event);
}

void Interaction::focus(View& view, const Id& requested) {
    // Callbacks can rebuild the item list and replace the editor map. Carry
    // stable identifiers across them and reacquire the destination each time.
    const auto* item=view.find(requested);
    const Id id=item && available(view,*item) ? requested : Id{};
    const Id old=view.focus;
    if (id==old) return;
    const Id editor=source(view.find(old));
    const bool leaving=!editor.empty() && editor!=source(view.find(id));
    view.focus=id;
    for (auto& key:keys_) if (key!=Free) key=Suppressed;
    if (!view.held.empty() && view.held!=id) {
        const Id held=view.held;
        view.held.clear();
        dragging_=false;
        send(view,held,{Input::Cancel});
    }
    send(view,old,{Input::Focus,0,0,0});
    if (leaving && blur) blur(editor);
    if (view.focus==id) send(view,id,{Input::Focus,0,0,1});
}

void Interaction::cancel(View& view, bool relayout) {
    const Id held=view.held, focused=view.focus;
    view.held.clear();
    view.hover.clear();
    dragging_=false;
    keys_.fill(Free);
    for (auto& entry:view.editors) entry.second.stops.clear();
    send(view,focused,{Input::Cancel});
    if (held!=focused) send(view,held,{Input::Cancel});
    const auto* item=view.find(view.focus);
    if (!(relayout && item && item->role==Role::Input && available(view,*item))) focus(view,{});
}

void Interaction::trigger(View& view, Id id) {
    const auto* item=view.find(id);
    if (!item || !available(view,*item) || item->role==Role::Surface) return;
    const Id input=source(item);
    if (!input.empty()) {
        // The input and its submit button may have different visibility
        // conditions. A retained draft alone is never an active source.
        const auto* field=view.find(input);
        if (!field || field->role!=Role::Input || !available(view,*field) ||
            view.editors.at(input).overflow) return;
    }
    if (activate) activate(id);
}

void Interaction::key(View& view, const Input& event) {
    const int code=event.value;
    if (code<0 || size_t(code)>=keys_.size()) return;
    const Id current=view.focus;
    const bool external=surface(view,current);
    const Owner owner=keys_[code];
    if (event.type==Input::KeyUp) {
        keys_[code]=Free;
        if (owner==External && external) send(view,current,event);
        return;
    }
    const auto* item=view.find(current);
    const bool editing=item && item->role==Role::Input && available(view,*item);
    const bool enter=code==Enter || code==NumEnter;
    const bool repeat=owner!=Free || (event.mods & Repeat);
    if (repeat && (owner==Free || owner==Suppressed || (owner==External)!=external ||
        enter || code==Escape || code==F6 || event.mods & (Ctrl|Alt) ||
        (code==Space && !editing && !external))) return;
    keys_[code]=Local;
    if (editing && code==Escape) {
        if (escape) escape(current);
        return;
    }
    for (const auto& shortcut:view.shortcuts) {
        if (shortcut.key!=code || shortcut.mods!=(event.mods & (Shift|Ctrl|Alt))) continue;
        const Id target=shortcut.id;
        const auto* control=view.find(target);
        if (repeat || !control || !available(view,*control)) return;
        if (control->role==Role::Input) {
            view.editors.at(target).selectAll();
            focus(view,target);
        } else if (control->role==Role::Button) trigger(view,target);
        return;
    }
    if (code==F6 || (code==Tab && !external)) {
        focus(view,adjacent(view,event.mods & Shift));
    } else if (external) {
        keys_[code]=External;
        send(view,current,event);
    } else if (editing) {
        if (enter && !(event.mods & (Ctrl|Alt))) trigger(view,current);
        else view.editors.at(current).key(code,event.mods);
    } else if (enter || code==Space) {
        trigger(view,current);
    } else if (current.empty() && !(event.mods & (Ctrl|Alt)) && printable(code,event.mods & Shift,event.mods)) {
        const auto* target=view.find(view.typeToFocus);
        if (target && target->role==Role::Input && available(view,*target)) {
            view.editors.at(target->id).key(code,event.mods);
            focus(view,view.typeToFocus);
            keys_[code]=Local;
        }
    }
}

bool Interaction::input(View& view, const Input& event) {
    if (event.type==Input::Cancel || (event.type==Input::Focus && !event.value)) {
        cancel(view);
        return true;
    }
    if (event.type==Input::Focus) return false;
    if (event.transfer()) {
        auto id=view.focus;
        if (id.empty()&&event.carriesText())id=view.typeToFocus;
        const auto* item=view.find(id);
        if (!item||!available(view,*item))return false;
        if(item->role==Role::Surface){send(view,id,event);return true;}
        if(item->role!=Role::Input)return false;
        if(view.focus!=id)focus(view,id);
        if(view.focus!=id||!view.editors.count(id))return false;
        auto& field=view.editors.at(id);
        if(event.selection())field.copy(event.value,event.type==Input::Cut);
        else field.insert(event.text);
        return true;
    }
    if (event.type==Input::KeyDown || event.type==Input::KeyUp) {
        key(view,event);
        return event.type==Input::KeyDown;
    }
    if (event.type==Input::Down && !view.held.empty()) cancel(view);
    const Id before=view.hover;
    const bool captured=!view.held.empty();
    view.hover=hit(view,event.x,event.y);
    if (before!=view.hover && before!=view.held) send(view,before,{Input::Cancel});
    if (event.type==Input::Down) {
        const auto* item=view.find(view.hover);
        view.held=item && available(view,*item) ? item->id : Id{};
        if (!view.held.empty() && item->role==Role::Input) {
            auto& editor=view.editors.at(view.held);
            if (view.focus!=view.held) editor.selectAll();
            else editor.caret=editor.anchor=indexAt(editor,event.x);
            anchorX_=event.x;
            dragging_=false;
        }
        focus(view,view.held);
        send(view,view.held,event);
    } else if (event.type==Input::Move) {
        const auto* item=view.find(view.held);
        if (item && item->role==Role::Input && available(view,*item)) {
            auto& editor=view.editors.at(view.held);
            if (!dragging_ && std::abs(int64_t(event.x)-anchorX_)>3) {
                editor.anchor=indexAt(editor,anchorX_);
                dragging_=true;
            }
            if (dragging_) editor.caret=indexAt(editor,event.x);
        } else if (captured && view.held!=view.hover) {
            // Crossing a boundary cancels the click even after re-entry.
            const Id held=view.held;
            view.held.clear();
            send(view,held,{Input::Cancel});
        } else send(view,view.hover,event);
    } else if (event.type==Input::Up) {
        const Id held=view.held;
        view.held.clear();
        dragging_=false;
        const auto* item=view.find(held);
        if (held!=view.hover) send(view,held,{Input::Cancel});
        else if (item && item->role==Role::Button) trigger(view,held);
        else send(view,held,event);
    } else if (event.type==Input::Wheel) send(view,view.hover,event);
    return event.type!=Input::Move || captured || before!=view.hover;
}

} // namespace canvas::native
