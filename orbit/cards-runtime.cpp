// Offline card producer. No seat, framebuffer, network or model endpoint.
#ifdef AIOS_CARDS
#include "cards-fixtures.hpp"
#else
#include "widget-sdk.hpp"
#include <deque>
#endif
#include "surface.hpp"
#include <glib-unix.h>
#include <wpe/headless/wpe-headless.h>
#include <wpe/webkit.h>
#include "wpe-input.hpp"
#include <array>
#include <cstdio>
#include <memory>
#include <unistd.h>

namespace {
using orbit::Input;

long long nowMs() { return static_cast<long long>(g_get_monotonic_time()/1000); }

struct Document {
    int index;
    orbit::Client& client;
    WebKitWebView* web = nullptr;
    WPEView* view = nullptr; // Borrowed until web is released.
    orbit::SurfacePixels pixels;
    orbit::WebInput editor;
    uint64_t configuration = 0, firstFrame = 0;
    int width = 0, height = 0;
    bool pending = false, ready = false, failed = false;
#ifdef AIOS_CARDS
    uint32_t lastMarker = 0;
#else
    uint32_t stamp = 0;
    bool loaded = false;
    std::string incoming;
    // WebKit serializes physical keys, but editing commands use a separate
    // channel. Keep raw keys pipelined. Only cross from one queue to another
    // after the DOM has seen the previous pointer release or keydown.
    std::deque<Input> deferred;
    static constexpr long long inputStallMs = 2000;
    unsigned pendingKeys = 0;
    long long inputDeadline = 0;
    bool waitingForClick = false;
    bool blocked(const Input& e) const {
        return waitingForClick || (pendingKeys && e.transfer());
    }
    void drain(){
        if(!client.visible()||configuration!=client.configuration()||!focused){
            deferred.clear();
            inputDeadline=0;
            return;
        }
        while(!deferred.empty()&&!blocked(deferred.front())){
            auto next=std::move(deferred.front());
            deferred.pop_front();
            dispatch(next);
        }
        // Time out an unresponsive renderer, never the total duration of
        // a burst that continues to make progress across multiple barriers.
        inputDeadline=waitingForClick||!deferred.empty()?nowMs()+inputStallMs:0;
    }
    void releaseClick(){
        if(!waitingForClick)return;
        waitingForClick=false;
        drain();
    }
    void releaseKey(){
        if(!pendingKeys)return;
        --pendingKeys;
        if(waitingForClick||deferred.empty())return;
        if(!pendingKeys)drain();
        else inputDeadline=nowMs()+inputStallMs;
    }
#endif
    bool inside = false, pressed = false, focused = false;
    int x = 0, y = 0;

    Document(int i, orbit::Client& output) : index(i), client(output) {}
    ~Document() {
        if (view) g_signal_handlers_disconnect_by_data(view, this);
        if (!web) return;
        auto* manager = webkit_web_view_get_user_content_manager(web);
        g_signal_handlers_disconnect_by_data(manager, this);
        g_signal_handlers_disconnect_by_data(web, this);
        webkit_web_view_stop_loading(web);
        g_object_unref(web);
        std::fprintf(stderr, "CARDS_RELEASED %d\n", index);
    }

    bool start() {
        // WPE's internal selection lives on WPEDisplay. Give each card a
        // private headless display so even an in-flight copy cannot observe
        // a different card's selection while the user is switching windows.
        auto* display = wpe_display_headless_new();
        if (!display) return false;
        if (!wpe_display_connect(display, nullptr)) {
            g_object_unref(display);
            return false;
        }
        auto* session = webkit_network_session_new_ephemeral();
        if (!session) {
            g_object_unref(display);
            return false;
        }
        web = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,
            "display", display, "network-session", session, nullptr));
        g_object_unref(session);
        g_object_unref(display);
        if (!web) return false;
        view = webkit_web_view_get_wpe_view(web);
        if (!view || !wpe_view_get_toplevel(view)) return false;
        auto* settings = webkit_web_view_get_settings(web);
        webkit_settings_set_allow_file_access_from_file_urls(settings, FALSE);
        webkit_settings_set_allow_universal_access_from_file_urls(settings, FALSE);
        webkit_settings_set_allow_top_navigation_to_data_urls(settings, FALSE);
        webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);
        webkit_settings_set_javascript_can_access_clipboard(settings, FALSE);
        webkit_settings_set_enable_developer_extras(settings, FALSE);
        webkit_settings_set_enable_media(settings, FALSE);
        webkit_settings_set_enable_media_stream(settings, FALSE);
        webkit_settings_set_enable_webrtc(settings, FALSE);
        webkit_settings_set_enable_webgl(settings, FALSE);
        g_signal_connect(web, "permission-request", G_CALLBACK(+[](
            WebKitWebView*, WebKitPermissionRequest* request, gpointer) -> gboolean {
            webkit_permission_request_deny(request);
            return TRUE;
        }), nullptr);
        g_signal_connect(web, "web-process-terminated", G_CALLBACK(+[](
            WebKitWebView*, WebKitWebProcessTerminationReason, Document* self) {
            self->failed = true;
        }), this);
        g_signal_connect(view, "buffer-rendered", G_CALLBACK(rendered), this);
#ifdef AIOS_CARDS
        // Record the script's duration separately from the time the UI
        // process receives the messages. Under load IPC delivery may lag.
        if (index == 0) {
            auto* manager = webkit_web_view_get_user_content_manager(web);
            g_signal_connect(manager, "script-message-received::stall", G_CALLBACK(+[](
                WebKitUserContentManager*, JSCValue* value, Document*) {
                if (!jsc_value_is_number(value)) return;
                const int elapsed = jsc_value_to_int32(value);
                if (elapsed >= 0)
                    std::fprintf(stderr, "CARDS_STALL %s ms=%lld script_ms=%d\n",
                        elapsed ? "end" : "start", nowMs(), elapsed);
            }), this);
            if (!webkit_user_content_manager_register_script_message_handler(manager, "stall", nullptr))
                return false;
        }
        auto html = card_test::document(card_test::fixtures[index]);
        const char* page=html.c_str();
#else
        // A card gets one packaged document. Even a user gesture inside
        // that document cannot turn it into a browser or open a new view.
        g_signal_connect(web,"decide-policy",G_CALLBACK(+[](
            WebKitWebView*,WebKitPolicyDecision* decision,WebKitPolicyDecisionType type,
            Document* self)->gboolean{
            if(type==WEBKIT_POLICY_DECISION_TYPE_RESPONSE)return FALSE;
            if(type==WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION&&!self->loaded){
                auto* action=webkit_navigation_policy_decision_get_navigation_action(
                    WEBKIT_NAVIGATION_POLICY_DECISION(decision));
                auto* request=webkit_navigation_action_get_request(action);
                if(request&&!g_strcmp0(webkit_uri_request_get_uri(request),"about:blank"))return FALSE;
            }
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }),this);
        auto* manager=webkit_web_view_get_user_content_manager(web);
        g_signal_connect(manager,"script-message-received::widget",G_CALLBACK(+[](
            WebKitUserContentManager*,JSCValue* value,Document* self){
            if(!jsc_value_is_string(value))return;
            char* line=jsc_value_to_string(value);
            const std::string data=line?line:"";
            g_free(line);
            if(data=="pointer-ready")return self->releaseClick();
            if(data=="key-ready")return self->releaseKey();
            if(data.empty()||data.size()>48*1024)self->failed=true;
            constexpr size_t width=orbit::surfaceMaxMessage-1;
            for(size_t n=0;!self->failed&&n<data.size();n+=width){
                const auto fragment=std::string(n+width<data.size()?"+":"!")+data.substr(n,width);
                if(!self->client.send(fragment))self->failed=true;
            }
        }),this);
        if(!webkit_user_content_manager_register_script_message_handler(manager,"widget",nullptr))return false;
        g_signal_connect(web,"load-changed",G_CALLBACK(+[](
            WebKitWebView*,WebKitLoadEvent event,Document* self){
            if(event==WEBKIT_LOAD_FINISHED){
                if(self->loaded||!self->client.send("WIDGET/1"))self->failed=true;
                self->loaded=true;
            }
        }),this);
        // Only the packaged runtime is executable. Untrusted HTML is
        // delivered later as data and never interpolated into this source.
        char* nonce=g_uuid_string_random();
        auto html=orbit::widget::page(nonce);
        g_free(nonce);
        const char* page=html.c_str();
#endif
        configure();
        wpe_view_set_visible(view, client.visible());
        webkit_web_view_load_html(web,page,nullptr);
        return true;
    }

#ifndef AIOS_CARDS
    bool deliver(const std::string& packet){
        if(packet.size()<2||(packet.front()!='+'&&packet.front()!='!')||
           incoming.size()+packet.size()-1>65536)return false;
        incoming.append(packet,1,std::string::npos);
        if(packet.front()=='+')return true;
        if(incoming.find('\0')!=incoming.npos||
           !g_utf8_validate(incoming.data(),incoming.size(),nullptr))return false;
        // Keep executable source constant even for quotes, markup, multiline
        // data and non-ASCII labels. WebKit marshals the argument separately.
        GVariantDict args;
        g_variant_dict_init(&args,nullptr);
        g_variant_dict_insert(&args,"packet","s",incoming.c_str());
        auto* dictionary=g_variant_ref_sink(g_variant_dict_end(&args));
        webkit_web_view_call_async_javascript_function(web,
            "WidgetSDK.deliver(JSON.parse(packet))",-1,dictionary,nullptr,nullptr,nullptr,nullptr,nullptr);
        g_variant_unref(dictionary);
        incoming.clear();
        return true;
    }
#endif
    void configure() {
        if (configuration == client.configuration()) return;
        editor.cancel();
        cancel();
        configuration = client.configuration();
        firstFrame = 0;
        if (width == client.width() && height == client.height()) {
            // Several coalesced resizes may end at the original dimensions.
            pending = pixels.data() != nullptr;
            return;
        }
        width = client.width();
        height = client.height();
        pending = false;
        pixels.clear();
        wpe_toplevel_resize(wpe_view_get_toplevel(view), width, height);
    }

    static void rendered(WPEView*, WPEBuffer* buffer, Document* self) {
        if (self->failed || wpe_buffer_get_width(buffer) != self->width ||
            wpe_buffer_get_height(buffer) != self->height) return;
        if (!WPE_IS_BUFFER_SHM(buffer) ||
            wpe_buffer_shm_get_format(WPE_BUFFER_SHM(buffer)) != WPE_PIXEL_FORMAT_ARGB8888) {
            self->failed = true;
            return;
        }
        // WPE owns the data only for this callback. Keep the newest private
        // snapshot until an App Surface slot has been released for reuse.
        auto* shm = WPE_BUFFER_SHM(buffer);
        auto* bytes = wpe_buffer_shm_get_data(shm);
        gsize size = 0;
        auto* data = bytes ? static_cast<const uint8_t*>(g_bytes_get_data(bytes, &size)) : nullptr;
        if (!self->pixels.copyArgb(data, size, wpe_buffer_shm_get_stride(shm), self->width, self->height)) {
            self->failed = true;
            return;
        }
#ifndef AIOS_CARDS
        auto* rgb=self->pixels.prepare(self->width,self->height);
        if(self->width<3||!rgb||(rgb[1]&0xffffff)!=0x12e9a2)return;
        self->stamp=rgb[0]&0xffffff;
        rgb[0]=rgb[1]=rgb[2];
        if(!self->stamp)return;
#endif
        self->pending = true;
        self->submit();
    }

    void submit() {
        if (!pending || !client.visible() || configuration != client.configuration()) return;
#ifdef AIOS_CARDS
        if (!client.submit(pixels.data(), width, height)) return;
#else
        if (!stamp || !client.submit(pixels.data(), width, height, std::to_string(stamp))) return;
#endif
        pending = false;
        // Input readiness follows actual presentation, independently of the
        // diagnostic marker used by the offline test.
        if (!firstFrame) firstFrame = client.submitted();
#ifdef AIOS_CARDS
        if (width > 8 && height > 8) {
            const auto marker = pixels.data()[8 * width + 8] & 0xffffff;
            if (marker != 0xff0000 && marker != 0x00ff00) return;
            if (lastMarker != marker) {
                lastMarker = marker;
                std::fprintf(stderr, "CARDS_MARK %d %s ms=%lld\n", index,
                             marker == 0xff0000 ? "red" : "green", nowMs());
            }
        }
#endif
    }

    void send(WPEEvent* event) {
        if (!event) return;
        wpe_view_event(view, event);
        wpe_event_unref(event);
    }
    // Losing focus stops pointer and key delivery. A copy already sent to
    // WebKit can still complete for this document, bounded by its ticket.
    void cancel() {
#ifndef AIOS_CARDS
        waitingForClick=false;
        inputDeadline=0;
        deferred.clear();
        // The same WebView can regain focus. Already dispatched keys still
        // produce acknowledgements, which must not unblock a later key.
#endif
        const auto now = static_cast<guint32>(nowMs());
        if (inside) send(wpe_event_pointer_move_new(WPE_EVENT_POINTER_LEAVE, view,
            WPE_INPUT_SOURCE_MOUSE, now, WPEModifiers(0), -1, -1, 0, 0));
        if (pressed) send(wpe_event_pointer_button_new(WPE_EVENT_POINTER_UP, view,
            WPE_INPUT_SOURCE_MOUSE, now, WPEModifiers(0), WPE_BUTTON_PRIMARY, -1, -1, 0));
        pressed = inside = false;
    }
    void focus(bool value) {
        focused = value;
        if (!value) cancel();
        if (value && !wpe_view_get_has_focus(view)) wpe_view_focus_in(view);
        if (!value && wpe_view_get_has_focus(view)) wpe_view_focus_out(view);
    }
    void input(const Input& in) {
        if (in.type == Input::Cancel) return cancel();
        if (in.type == Input::Focus) return focus(in.value != 0);
        if (!firstFrame || client.presented() < firstFrame) return;
#ifndef AIOS_CARDS
        if(!deferred.empty()||blocked(in)){
            if(!inputDeadline)inputDeadline=nowMs()+inputStallMs;
            if(in.type==Input::Move&&!deferred.empty()&&deferred.back().type==Input::Move)
                deferred.back()=in;
            else if(deferred.size()<128)deferred.push_back(in);
            else failed=true;
            return;
        }
#endif
        dispatch(in);
    }
    void dispatch(const Input& in) {
        const auto now = static_cast<guint32>(nowMs());
        if(in.transfer()){
            if(!focused)return;
            editor.event(web,view,in);
#ifndef AIOS_CARDS
            // The same WebKit connection serializes the edit and this
            // acknowledgement after any Core field write, even on a no-op.
            if(in.type!=Input::Copy)
                webkit_web_view_call_async_javascript_function(web,"WidgetSDK.edited()",-1,
                    nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
#endif
            return;
        }
        auto mods = [&] { return orbit::webModifiers(in.mods,pressed); };
        if (in.type == Input::KeyUp || in.type == Input::KeyDown) {
            if (!focused || in.value < 1 || in.value > 767) return;
            const guint code = in.value + 8;
            guint symbol = 0;
            if (orbit::webSymbol(view,in,mods(),symbol)) {
#ifndef AIOS_CARDS
                if(in.type==Input::KeyDown)++pendingKeys;
#endif
                send(wpe_event_keyboard_new(in.type == Input::KeyUp ? WPE_EVENT_KEYBOARD_KEY_UP :
                    WPE_EVENT_KEYBOARD_KEY_DOWN, view, WPE_INPUT_SOURCE_KEYBOARD, now, mods(), code, symbol));
            }
            return;
        }
        if (in.x < 0 || in.y < 0 || in.x >= width || in.y >= height) return cancel();
        if (in.type == Input::Up && !pressed) return;
        if (!inside || in.x != x || in.y != y) {
            send(wpe_event_pointer_move_new(inside ? WPE_EVENT_POINTER_MOVE : WPE_EVENT_POINTER_ENTER,
                view, WPE_INPUT_SOURCE_MOUSE, now, mods(), in.x, in.y, inside ? in.x-x : 0, inside ? in.y-y : 0));
            inside = true;
            x = in.x;
            y = in.y;
        }
        if (in.type == Input::Down || in.type == Input::Up) {
            if (pressed == (in.type == Input::Down)) return;
            pressed = in.type == Input::Down;
            if (pressed) focus(true);
#ifndef AIOS_CARDS
            else {
                waitingForClick=true;
                inputDeadline=nowMs()+inputStallMs;
            }
#endif
            const auto count = pressed ? wpe_view_compute_press_count(view, x, y, WPE_BUTTON_PRIMARY, now) : 0;
            send(wpe_event_pointer_button_new(pressed ? WPE_EVENT_POINTER_DOWN : WPE_EVENT_POINTER_UP,
                view, WPE_INPUT_SOURCE_MOUSE, now, mods(), WPE_BUTTON_PRIMARY, x, y, count));
#ifdef AIOS_CARDS
            std::fprintf(stderr, "CARDS_POINTER %d %s ms=%u\n", index, pressed ? "down" : "up", now);
#endif
        } else if (in.type == Input::Wheel && in.value) {
            send(wpe_event_scroll_new(view, WPE_INPUT_SOURCE_MOUSE, now, mods(), 0, in.value, FALSE, FALSE, x, y));
        }
    }

    bool tick() {
        if (failed) return false;
        configure();
        if (bool(wpe_view_get_visible(view)) != client.visible()) {
            if (!client.visible()) focus(false);
            wpe_view_set_visible(view, client.visible());
        }
        if (!ready && firstFrame && client.presented() >= firstFrame) {
            std::fprintf(stderr, "CARDS_READY %d size=%dx%d\n", index, width, height);
            ready = true;
        }
        Input ev;
        while (client.input(ev)) if (client.visible()) input(ev);
        std::string msg;
#ifdef AIOS_CARDS
        if (client.receive(msg)) return false;
#else
        while(client.receive(msg))if(!deliver(msg))return false;
#endif
        submit();
        return true;
    }
};

struct Slot {
    int index = 0;
    orbit::Client client;
    std::unique_ptr<Document> document;
    guint source = 0;

    void reset() {
        document.reset();
        client.disconnect();
        source = 0;
    }
    bool receive() {
        if (!client.poll() || client.closing()) return false;
        if (!client.configuration()) return true;
        if (!document) {
            document = std::make_unique<Document>(index, client);
            if (!document->start()) return false;
        }
        return document->tick();
    }
    void check() {
        if(document)document->editor.poll(document->view,[&](int ticket,const std::string& text){
            client.selection(ticket,text);
        });
#ifndef AIOS_CARDS
        if(document&&document->inputDeadline&&nowMs()>=document->inputDeadline){
            // Never replay queued edits into an unknown focus after a stall.
            if(!document->deferred.empty())document->failed=true;
            document->inputDeadline=0;
            document->waitingForClick=false;
        }
#endif
        if (document && document->failed) {
            std::fprintf(stderr, "CARDS_ERROR %d\n", index);
            g_source_remove(source);
            reset();
        }
        if (source) return;
        auto path = "/run/cards/card" + std::to_string(index);
        if (!client.connect(path.c_str(), 1000)) return;
        source = g_unix_fd_add(client.fd(), GIOCondition(G_IO_IN | G_IO_HUP | G_IO_ERR),
            +[](int, GIOCondition, gpointer data) -> gboolean {
                auto& slot = *static_cast<Slot*>(data);
                if (slot.receive()) return G_SOURCE_CONTINUE;
                slot.reset();
                return G_SOURCE_REMOVE;
            }, this);
    }
};
#ifdef AIOS_CARDS
using Slots = std::array<Slot, std::size(card_test::fixtures)>;
#else
using Slots = std::array<Slot, 10>;
#endif
}

int main() {
    if (getuid() != 1004) return 1;
    g_setenv("WPE_PLATFORM", "headless", TRUE);
    g_setenv("LIBGL_ALWAYS_SOFTWARE", "1", TRUE);
    g_setenv("WEBKIT_SKIA_ENABLE_CPU_RENDERING", "1", TRUE);
    g_setenv("EGL_PLATFORM", "surfaceless", TRUE);
    Slots slots;
    for (size_t i=0; i<slots.size(); ++i) slots[i].index = int(i);
    // A closed card has no listener. A new session starts only when the
    // compositor creates a fresh endpoint and sends a new Configure.
    g_timeout_add(120, +[](gpointer data) -> gboolean {
        for (auto& slot : *static_cast<Slots*>(data)) slot.check();
        return G_SOURCE_CONTINUE;
    }, &slots);
    std::fprintf(stderr, "CARDS_RUNTIME started\n");
    g_main_loop_run(g_main_loop_new(nullptr, FALSE));
    return 0;
}
