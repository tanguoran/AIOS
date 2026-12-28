#include "engine.hpp"
#include "surface.hpp"
#include "site.hpp"

#include <wpe/headless/wpe-headless.h>
#include <wpe/webkit.h>
#include "wpe-input.hpp"
#include "wpe-download.hpp"

#include <utility>

namespace orbit {
namespace {

guint32 eventTime() {
    return static_cast<guint32>(g_get_monotonic_time() / 1000);
}



} // namespace

struct Engine::Impl {
    Engine& owner;
    WebInput editor;
    WebKitWebView* web = nullptr;
    WPEView* view = nullptr; // Borrowed from web.
    int width = 0, height = 0;
    int pointerX = 0, pointerY = 0;
    bool inside = false, pressed = false, focused = false;
    bool publicMode = false;
    bool dirty = true;
    uint64_t document = 0;
    unsigned renderedCount = 0, copiedCount = 0, releasedCount = 0;
    std::string committed, error, pendingLink;
    gint64 activationDeadline = 0;
    bool chooseLocation=false;
    download::Transfers downloads;
    SurfacePixels pixels;
    bool pending=false;

    explicit Impl(Engine& engine) : owner(engine) {}

    ~Impl() {
        downloads.items.clear();
        if (view) g_signal_handlers_disconnect_by_data(view, this);
        if (web) {
            g_signal_handlers_disconnect_by_data(webkit_web_view_get_network_session(web),this);
            g_printerr("orbit-engine: rendered=%u copied=%u dropped=%u released=%u\n",
                       renderedCount, copiedCount, renderedCount - copiedCount, releasedCount);
            g_signal_handlers_disconnect_by_data(web, this);
            webkit_web_view_stop_loading(web);
            g_object_unref(web);
        }
    }

    void fail(const char* code) {
        if (error == code) return;
        error = code;
        dirty = true;
    }

    bool permits(const char* uri) const {
        return uri && *uri && (!publicMode || g_ascii_strncasecmp(uri, "https://", 8) == 0)
            && owner.allowed && owner.allowed(uri);
    }

    bool trustedCommit() const {
        // Only query the current main frame at LOAD_COMMITTED. The provisional
        // URI, a successful CONNECT or a prior page's certificate cannot attest it.
        auto* session = webkit_web_view_get_network_session(web);
        GTlsCertificate* certificate = nullptr;
        GTlsCertificateFlags errors{};
        return session && webkit_network_session_get_tls_errors_policy(session) == WEBKIT_TLS_ERRORS_POLICY_FAIL
            && webkit_web_view_get_tls_info(web, &certificate, &errors) && certificate && !errors;
    }

    void notify() {
        if (!dirty || !web || !owner.state) return;
        dirty = false;
        owner.state(committed, webkit_web_view_is_loading(web),
                    webkit_web_view_can_go_back(web), webkit_web_view_can_go_forward(web), error);
    }

    void invalidateDocument() {
        // A pointer-up from a previous document must never reach its replacement.
        cancelActivation();
        downloads.clear();
        ++document;
        pending=false;
        pixels.clear();
        committed.clear();
        pressed = inside = focused = false;
        dirty = true;
    }

    void cancelActivation() {
        activationDeadline = 0;
        pendingLink.clear();
    }

    const char* requestIssue(WebKitURIRequest* request) const {
        if (!request) return "policy";
        if (g_strcmp0(webkit_uri_request_get_http_method(request), "GET")) return "method";
        const char* uri = webkit_uri_request_get_uri(request);
        if (publicMode && uri) {
            if (auto* issue = publicAddressIssue(uri)) return issue;
        }
        return permits(uri) ? nullptr : "policy";
    }

    // A new browsing context gets neither an opener nor a second WebView.
    // Accept at most one destination per real Canvas activation. Defer it
    // until after the WebKit callback, so stop/hide/navigation can revoke it.
    void openHere(WebKitNavigationAction* action) {
        if (!action || !webkit_navigation_action_is_user_gesture(action) ||
            !focused || committed.empty() || !wpe_view_get_mapped(view) ||
            !activationDeadline || g_get_monotonic_time() > activationDeadline) return;
        activationDeadline = 0;
        auto* request = webkit_navigation_action_get_request(action);
        if (const char* issue = requestIssue(request)) return fail(issue);
        pendingLink = webkit_uri_request_get_uri(request);
    }

    static gboolean policy(WebKitWebView*, WebKitPolicyDecision* decision,
                           WebKitPolicyDecisionType type, Impl* self) {
        const char* rejection = "policy";
        bool report = false;
        if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION ||
            type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
            auto* action = webkit_navigation_policy_decision_get_navigation_action(
                WEBKIT_NAVIGATION_POLICY_DECISION(decision));
            if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
                self->openHere(action);
                webkit_policy_decision_ignore(decision);
                return TRUE;
            }
            auto* request = webkit_navigation_action_get_request(action);
            rejection = self->requestIssue(request);
            if(!rejection){
                auto* uri=webkit_uri_request_get_uri(request);
                // Same-tab links consume one real input release. A document,
                // an iframe or a model navigation alone cannot mint a grant.
                if(webkit_navigation_action_is_user_gesture(action)&&self->focused&&
                   !self->committed.empty()&&wpe_view_get_mapped(self->view)&&
                   self->activationDeadline>=g_get_monotonic_time()){
                    self->downloads.allow(uri,self->chooseLocation);
                    self->activationDeadline=0;
                }else if(webkit_navigation_action_is_redirect(action)&&self->downloads.pending()&&
                         webkit_web_view_is_loading(self->web)){
                    self->downloads.uri=uri;
                }
            }
            // A subframe can request a disallowed URL while the top page is
            // healthy. A frame name alone cannot identify a main navigation.
            report = self->committed.empty() || webkit_navigation_action_is_user_gesture(action)
                || (request && webkit_web_view_is_loading(self->web)
                    && !g_strcmp0(webkit_uri_request_get_uri(request), webkit_web_view_get_uri(self->web)));
        } else if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
            auto* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
            report = webkit_response_policy_decision_is_main_frame_main_resource(response);
            rejection = self->requestIssue(webkit_response_policy_decision_get_request(response));
            auto* reply = webkit_response_policy_decision_get_response(response);
            if (!rejection && (download::attachment(reply)||
                !webkit_response_policy_decision_is_mime_type_supported(response))) {
                const auto status = reply ? webkit_uri_response_get_status_code(reply) : 0;
                auto* uri=reply?webkit_uri_response_get_uri(reply):nullptr;
                if(report&&status==200&&self->permits(uri)&&self->downloads.matches(uri)){
                    webkit_policy_decision_download(decision);
                    return TRUE;
                }
                rejection = status == 502 ? "network" : status == 403 ? "forbidden" : "unsupported";
            }
        }
        if (rejection) {
            if (report) self->fail(rejection);
            webkit_policy_decision_ignore(decision);
        } else {
            webkit_policy_decision_use(decision);
        }
        return TRUE;
    }

    static void load(WebKitWebView* web, WebKitLoadEvent event, Impl* self) {
        self->dirty = true;
        if (event == WEBKIT_LOAD_STARTED) {
            self->cancelActivation();
            self->editor.cancel();
            self->error.clear();
        }
        if (event != WEBKIT_LOAD_COMMITTED) return self->notify();
        // get_uri() during provisional loads names the candidate. Only the
        // commit is evidence of which document actually replaced the old one.
        self->invalidateDocument();
        const char* uri = webkit_web_view_get_uri(web);
        const bool permitted = self->permits(uri);
        if (!permitted || (self->publicMode && !self->trustedCommit())) {
            self->fail(permitted ? "tls" : "policy");
            self->notify();
            webkit_web_view_stop_loading(web);
            return;
        }
        self->committed = uri;
        if (auto* resource = webkit_web_view_get_main_resource(web)) {
            auto* response = webkit_web_resource_get_response(resource);
            if (response && webkit_uri_response_get_status_code(response) >= 400)
                self->fail(webkit_uri_response_get_status_code(response) == 403 ? "forbidden" : "http");
        }
        // The host drops pixels on a navigation commit. Publish that state
        // before a frame from the new document can enter the same pump turn.
        self->notify();
    }

    static gboolean failed(WebKitWebView*, WebKitLoadEvent, const char*, GError* reason,
                           Impl* self) {
        if (!g_error_matches(reason, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED)
            && !g_error_matches(reason, WEBKIT_POLICY_ERROR,
                                WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE)
            && self->error.empty())
            self->fail("network");
        // Suppress WebKit's default substitute document and its raw URI.
        return TRUE;
    }

    static void rendered(WPEView*, WPEBuffer* buffer, Impl* self) {
        // WPEViewHeadless owns committed buffers. It releases the previous
        // buffer itself on the next frame. Copy now, never hold a GBytes span.
        ++self->renderedCount;
        if (!self->owner.frame || self->committed.empty() || !wpe_view_get_mapped(self->view)) return;
        if (wpe_buffer_get_width(buffer) != self->width ||
            wpe_buffer_get_height(buffer) != self->height) return;
        if (!WPE_IS_BUFFER_SHM(buffer)) return self->fail("renderer");
        auto* shm = WPE_BUFFER_SHM(buffer);
        if (wpe_buffer_shm_get_format(shm) != WPE_PIXEL_FORMAT_ARGB8888)
            return self->fail("renderer");

        auto* bytes = wpe_buffer_shm_get_data(shm);
        gsize size = 0;
        auto* data = bytes ? static_cast<const uint8_t*>(g_bytes_get_data(bytes, &size)) : nullptr;
        const size_t stride = wpe_buffer_shm_get_stride(shm);
        if (!self->pixels.copyArgb(data,size,stride,self->width,self->height))
            return self->fail("renderer");
        if (!self->copiedCount++)
            g_printerr("orbit-engine: renderer=shm width=%d height=%d stride=%zu\n",
                       self->width, self->height, stride);
        self->pending=true;
    }

    void send(WPEEvent* event) {
        if (!event) return;
        wpe_view_event(view, event);
        wpe_event_unref(event);
    }

    // A focus change must not discard the user's asynchronous copy.
    // Navigation, a new configuration or a newer ticket invalidates it.
    void cancel() {
        cancelActivation();
        // Never turn a cancelled press into a release on a live control.
        if (inside) {
            send(wpe_event_pointer_move_new(WPE_EVENT_POINTER_LEAVE, view, WPE_INPUT_SOURCE_MOUSE,
                eventTime(), webModifiers(0, false), -1, -1, 0, 0));
        }
        if (pressed) {
            send(wpe_event_pointer_button_new(WPE_EVENT_POINTER_UP, view, WPE_INPUT_SOURCE_MOUSE,
                eventTime(), webModifiers(0, false), WPE_BUTTON_PRIMARY, -1, -1, 0));
        }
        pressed = inside = false;
    }

    void setFocus(bool value) {
        focused = value;
        if (value) {
            if (!wpe_view_get_has_focus(view)) wpe_view_focus_in(view);
        } else {
            cancel();
            if (wpe_view_get_has_focus(view)) wpe_view_focus_out(view);
        }
    }

    void receive(const Input& in) {
        if (in.type == Input::Focus) return setFocus(in.value != 0);
        if (in.type == Input::Cancel) return cancel();
        if (committed.empty()) return;
        if(in.transfer()){
            if(focused)editor.event(web,view,in);
            return;
        }
        const auto time = eventTime();
        if (in.type == Input::KeyDown || in.type == Input::KeyUp) {
            if (!focused || in.value < 1 || in.value > 767) return;
            // XKB evdev hardware keycodes start eight above Linux KEY_*.
            const guint keycode = static_cast<guint>(in.value) + 8;
            const auto flags = webModifiers(in.mods, pressed);
            guint keyval = 0;
            if (webSymbol(view,in,flags,keyval)) {
                // Key repeats remain page input but cannot renew popup permission.
                if (in.type == Input::KeyDown && !(in.mods & 8) &&
                    (in.value == 28 || in.value == 96 || in.value == 57)){
                    chooseLocation=in.mods&1;
                    activationDeadline = g_get_monotonic_time() + G_USEC_PER_SEC;
                }
                auto type = in.type == Input::KeyDown ? WPE_EVENT_KEYBOARD_KEY_DOWN
                                                       : WPE_EVENT_KEYBOARD_KEY_UP;
                send(wpe_event_keyboard_new(type, view, WPE_INPUT_SOURCE_KEYBOARD, time,
                                             flags, keycode, keyval));
            }
            return;
        }
        if (in.x < 0 || in.y < 0 || in.x >= width || in.y >= height) return cancel();
        if (in.type == Input::Up && !pressed) return;
        if (!inside || pointerX != in.x || pointerY != in.y) {
            send(wpe_event_pointer_move_new(inside ? WPE_EVENT_POINTER_MOVE : WPE_EVENT_POINTER_ENTER,
                view, WPE_INPUT_SOURCE_MOUSE, time, webModifiers(in.mods, pressed), in.x, in.y,
                inside ? in.x - pointerX : 0, inside ? in.y - pointerY : 0));
            inside = true;
            pointerX = in.x;
            pointerY = in.y;
        }
        if (in.type == Input::Down || in.type == Input::Up) {
            bool down = in.type == Input::Down;
            if (down == pressed) return;
            if (down) setFocus(true);
            else if (focused) {
                chooseLocation=in.mods&1;
                activationDeadline = g_get_monotonic_time() + G_USEC_PER_SEC;
            }
            pressed = down;
            const guint count = down ?
                wpe_view_compute_press_count(view, in.x, in.y, WPE_BUTTON_PRIMARY, time) : 0;
            send(wpe_event_pointer_button_new(down ? WPE_EVENT_POINTER_DOWN : WPE_EVENT_POINTER_UP,
                view, WPE_INPUT_SOURCE_MOUSE, time, webModifiers(in.mods, pressed),
                WPE_BUTTON_PRIMARY, in.x, in.y, count));
        } else if (in.type == Input::Wheel && in.value) {
            send(wpe_event_scroll_new(view, WPE_INPUT_SOURCE_MOUSE, time, webModifiers(in.mods, pressed),
                                      0, in.value, FALSE, FALSE, in.x, in.y));
        }
    }
};

Engine::Engine() : impl(std::make_unique<Impl>(*this)) {}
Engine::~Engine() = default;
uint64_t Engine::documentEpoch() const { return impl->document; }

void Engine::setPublic(bool enabled) {
    if (!impl->web) impl->publicMode = enabled;
}

bool Engine::start(int width, int height) {
    if (impl->web || !validSurfaceSize(width, height)) return false;
    // Set before starting GLib/WebKit worker threads. Never ask WPE to take
    // ownership of the system's DRM device or seat.
    g_setenv("WEBKIT_GST_DISABLE_GL_SINK", "1", TRUE);
    g_setenv("GST_REGISTRY_FORK", "no", TRUE);
    g_setenv("WPE_PLATFORM", "headless", TRUE);
    g_setenv("LIBGL_ALWAYS_SOFTWARE", "1", TRUE);
    g_setenv("WEBKIT_SKIA_ENABLE_CPU_RENDERING", "1", TRUE);
    g_setenv("EGL_PLATFORM", "surfaceless", TRUE);
    auto* display = wpe_display_headless_new();
    if (!display) return false;
    if (!wpe_display_connect(display, nullptr)) {
        g_object_unref(display);
        return false;
    }
    auto* session = webkit_network_session_new_ephemeral();
    if (impl->publicMode) {
        // Use one default proxy with no ignore list. The guest's separate
        // network namespace also prevents direct egress if the proxy dies.
        auto* proxy = webkit_network_proxy_settings_new("http://127.0.0.1:8877", nullptr);
        if (!proxy) {
            g_object_unref(session);
            g_object_unref(display);
            return false;
        }
        webkit_network_session_set_proxy_settings(session, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, proxy);
        webkit_network_proxy_settings_free(proxy);
    } else {
        webkit_network_session_set_proxy_settings(session, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    }
    webkit_network_session_set_tls_errors_policy(session, WEBKIT_TLS_ERRORS_POLICY_FAIL);
    g_signal_connect(session, "download-started", G_CALLBACK(+[](
        WebKitNetworkSession*, WebKitDownload* item, Impl* self) {
        auto* request=webkit_download_get_request(item);
        if(webkit_download_get_web_view(item)!=self->web||self->requestIssue(request)||
           !self->downloads.start(item,self->publicMode)){
            // A script or a subframe cannot download on its own. Do not
            // replace the healthy main document's navigation status either.
            if(request&&self->downloads.matches(webkit_uri_request_get_uri(request))){
                self->downloads.clear();
                self->fail("policy");
            }
            webkit_download_cancel(item);
        }
    }),impl.get());
    impl->web = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display,
                                            "network-session", session, nullptr));
    g_object_unref(session);
    g_object_unref(display);
    auto* web = impl->web;
    if (!web) return false;
    impl->view = webkit_web_view_get_wpe_view(web);
    if (!impl->view || !wpe_view_get_toplevel(impl->view)) return false;
    auto* settings = webkit_web_view_get_settings(web);
    webkit_settings_set_allow_file_access_from_file_urls(settings, FALSE);
    webkit_settings_set_allow_universal_access_from_file_urls(settings, FALSE);
    webkit_settings_set_allow_top_navigation_to_data_urls(settings, FALSE);
    webkit_settings_set_allow_modal_dialogs(settings, FALSE);
    webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);
    webkit_settings_set_javascript_can_access_clipboard(settings, FALSE);
    webkit_settings_set_enable_developer_extras(settings, FALSE);
    webkit_settings_set_enable_write_console_messages_to_stdout(settings, FALSE);
    webkit_settings_set_enable_fullscreen(settings, FALSE);
    webkit_settings_set_enable_media(settings, TRUE);
    webkit_settings_set_enable_mediasource(settings, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(settings, TRUE);
    webkit_settings_set_media_playback_allows_inline(settings, TRUE);
    webkit_settings_set_enable_media_stream(settings, FALSE);
    webkit_settings_set_enable_webrtc(settings, FALSE);
    webkit_settings_set_enable_webgl(settings, FALSE);
    webkit_settings_set_enable_2d_canvas_acceleration(settings, FALSE);

    g_signal_connect(impl->view, "buffer-rendered", G_CALLBACK(Impl::rendered), impl.get());
    g_signal_connect(impl->view, "buffer-released", G_CALLBACK(+[](WPEView*, WPEBuffer*, Impl* self) {
        ++self->releasedCount;
    }), impl.get());
    g_signal_connect(web, "create", G_CALLBACK(+[](
        WebKitWebView*, WebKitNavigationAction* action, Impl* self) -> WebKitWebView* {
        self->openHere(action);
        return nullptr;
    }), impl.get());
    g_signal_connect(web, "decide-policy", G_CALLBACK(Impl::policy), impl.get());
    g_signal_connect(web, "load-changed", G_CALLBACK(Impl::load), impl.get());
    g_signal_connect(web, "load-failed", G_CALLBACK(Impl::failed), impl.get());
    g_signal_connect(web, "load-failed-with-tls-errors", G_CALLBACK(+[](
        WebKitWebView*, const char*, GTlsCertificate*, GTlsCertificateFlags, Impl* self) -> gboolean {
        self->fail("tls");
        return TRUE;
    }), impl.get());
    g_signal_connect(web, "web-process-terminated", G_CALLBACK(+[](
        WebKitWebView*, WebKitWebProcessTerminationReason, Impl* self) {
        self->invalidateDocument();
        self->fail("process");
        self->notify();
    }), impl.get());
    g_signal_connect(web, "permission-request", G_CALLBACK(+[](
        WebKitWebView*, WebKitPermissionRequest* request, gpointer) -> gboolean {
        webkit_permission_request_deny(request);
        return TRUE;
    }), nullptr);
    g_signal_connect(web, "script-dialog", G_CALLBACK(+[](
        WebKitWebView*, WebKitScriptDialog* dialog, gpointer) -> gboolean {
        // Handle synchronously. Dropping the final reference dismisses alerts
        // and cancels prompts without forwarding page text to the host.
        const auto type = webkit_script_dialog_get_dialog_type(dialog);
        if (type == WEBKIT_SCRIPT_DIALOG_CONFIRM || type == WEBKIT_SCRIPT_DIALOG_BEFORE_UNLOAD_CONFIRM)
            webkit_script_dialog_confirm_set_confirmed(dialog, FALSE);
        return TRUE;
    }), nullptr);
    g_signal_connect(web, "run-file-chooser", G_CALLBACK(+[](
        WebKitWebView*, WebKitFileChooserRequest* request, gpointer) -> gboolean {
        webkit_file_chooser_request_cancel(request);
        return TRUE;
    }), nullptr);
    g_signal_connect(web, "authenticate", G_CALLBACK(+[](
        WebKitWebView*, WebKitAuthenticationRequest* request, gpointer) -> gboolean {
        webkit_authentication_request_cancel(request);
        return TRUE;
    }), nullptr);
    resize(width, height);
    return wpe_view_get_width(impl->view) == width && wpe_view_get_height(impl->view) == height;
}

void Engine::resize(int width, int height) {
    if (!impl->view || !validSurfaceSize(width, height)) return;
    impl->editor.cancel();
    impl->cancel();
    // Multiple configurations may arrive in one poll. Returning to the same
    // size starts a new input lease, even if a static page needs no redraw.
    if (impl->width == width && impl->height == height) {
        impl->pending=!impl->committed.empty() && impl->pixels.data();
        return;
    }
    impl->pending=false;
    impl->pixels.clear();
    impl->width = width;
    impl->height = height;
    wpe_toplevel_resize(wpe_view_get_toplevel(impl->view), width, height);
}

void Engine::input(const Input& in) {
    if (impl->view && wpe_view_get_mapped(impl->view)) impl->receive(in);
}

void Engine::visibility(bool visible) {
    if (!impl->view || visible == bool(wpe_view_get_visible(impl->view))) return;
    if (!visible) impl->setFocus(false);
    wpe_view_set_visible(impl->view, visible);
}

void Engine::navigate(const std::string& url,bool user,bool ask) {
    impl->cancelActivation();
    impl->downloads.clear();
    if (!impl->web) return;
    if (url.find('\0') != std::string::npos || !impl->permits(url.c_str()))
        return impl->fail("policy");
    if(user)impl->downloads.allow(url.c_str(),ask);
    webkit_web_view_load_uri(impl->web, url.c_str());
}

void Engine::back() {
    impl->downloads.clear();
    impl->cancelActivation();
    if (impl->web && webkit_web_view_can_go_back(impl->web))
        webkit_web_view_go_back(impl->web);
}

void Engine::forward() {
    impl->downloads.clear();
    impl->cancelActivation();
    if (impl->web && webkit_web_view_can_go_forward(impl->web))
        webkit_web_view_go_forward(impl->web);
}

void Engine::reload() {
    impl->downloads.clear();
    impl->cancelActivation();
    if (impl->web && !impl->committed.empty()) webkit_web_view_reload(impl->web);
}

void Engine::stop() {
    impl->downloads.clear();
    impl->cancelActivation();
    if (impl->web && webkit_web_view_is_loading(impl->web))
        webkit_web_view_stop_loading(impl->web);
}

void Engine::tick() {
    // Bound the work per turn so animated pages cannot starve the control socket.
    for (int i = 0; i < 16 && g_main_context_iteration(nullptr, FALSE); ++i) {}
    impl->downloads.tick();
    if(selection)impl->editor.poll(impl->view,selection);
    if (!impl->pendingLink.empty()) {
        auto url = std::exchange(impl->pendingLink, {});
        if (impl->focused && wpe_view_get_mapped(impl->view)) navigate(url,true,impl->chooseLocation);
    }
    // Headless synthesizes focus once when the view is mapped. The seat in
    // this process is virtual and focus always belongs to Canvas.
    if (impl->view && !impl->focused && wpe_view_get_has_focus(impl->view))
        wpe_view_focus_out(impl->view);
    impl->notify();
    // State must precede its pixels. Keep one packed image until the socket
    // accepts it, a newer render replaces it, or the document/size changes.
    if (impl->pending && frame && frame(impl->pixels.data(),impl->width,impl->height))
        impl->pending=false;
}

} // namespace orbit
