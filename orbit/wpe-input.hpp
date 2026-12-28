#pragma once
#include "input_text.hpp"
#include "surface.hpp"
#include <wpe/webkit.h>

namespace orbit {
inline WPEModifiers webModifiers(int bits, bool button) {
    unsigned flags = button ? WPE_MODIFIER_POINTER_BUTTON1 : 0;
    if (bits & 1) flags |= WPE_MODIFIER_KEYBOARD_SHIFT;
    if (bits & 2) flags |= WPE_MODIFIER_KEYBOARD_CONTROL;
    if (bits & 4) flags |= WPE_MODIFIER_KEYBOARD_ALT;
    if (bits & canvas::input::capsMask) flags |= WPE_MODIFIER_KEYBOARD_CAPS_LOCK;
    return static_cast<WPEModifiers>(flags);
}

// Headless WPE has no NumLock flag. Preserve the physical keycode and
// supply the XKB keypad symbol corresponding to the system lock state.
inline bool webSymbol(WPEView* view, const Input& in, WPEModifiers flags, guint& value) {
    if (const char c=canvas::input::keypad(in.value, in.mods&1, in.mods)) {
        value=c=='.'?0xffae:0xffb0+c-'0';
        return true;
    }
    auto* map=wpe_display_get_keymap(wpe_view_get_display(view));
    return map && wpe_keymap_translate_keyboard_state(map, in.value+8, flags, 0,
                                                      &value, nullptr, nullptr, nullptr);
}

// Only serve an explicit keyboard copy request from a focused WebView.
// The headless WPE display's private clipboard is not the guest clipboard.
// Inserting text uses the editor, without a JS bridge or fake key sequence.
class WebInput {
    gint64 count=0,expires=0;
    int ticket=0;
public:
    void cancel(){ticket=0;}
    void event(WebKitWebView* web,WPEView* view,const Input& e){
        if(e.carriesText()&&canvas::input::cleanText(e.text)){
            webkit_web_view_execute_editing_command_with_argument(web,"InsertText",e.text.c_str());
        }else if(e.selection()&&e.value>0){
            auto* clipboard=wpe_display_get_clipboard(wpe_view_get_display(view));
            if(!clipboard)return;
            ticket=e.value;
            count=wpe_clipboard_get_change_count(clipboard);
            expires=g_get_monotonic_time()+1500000;
            webkit_web_view_execute_editing_command(web,e.type==Input::Copy?
                WEBKIT_EDITING_COMMAND_COPY:WEBKIT_EDITING_COMMAND_CUT);
        }
    }
    template<class Send>void poll(WPEView* view,Send send){
        if(!ticket)return;
        if(!view||g_get_monotonic_time()>=expires){cancel();return;}
        auto* b=wpe_display_get_clipboard(wpe_view_get_display(view));
        if(!b||wpe_clipboard_get_change_count(b)==count)return;
        const int request=ticket;
        cancel();
        auto* content=wpe_clipboard_get_content(b);
        const char* value=content?wpe_clipboard_content_get_text(content):nullptr;
        if(value&&canvas::input::cleanText(value)){
            send(request,std::string(value));
            return;
        }
        for(auto format:{"text/plain;charset=utf-8","text/plain","UTF8_STRING"}){
            gsize n=0;
            auto* chars=wpe_clipboard_read_text(b,format,&n);
            if(!chars)continue;
            std::string text;
            if(n<=canvas::input::maxText)text.assign(chars,n);
            g_free(chars);
            if(canvas::input::cleanText(text)){send(request,text);break;}
        }
    }
};
}
