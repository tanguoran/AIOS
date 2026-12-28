// Unprivileged headless Wayland compositor for one Linux application context.
// There is no desktop shell here. Only AIOS publishes geometry and focus.
#include "linux_wire.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <pixman.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/xwayland/xwayland.h>
#include <xkbcommon/xkbcommon.h>

struct view {
    struct wl_list link;
    struct wlr_surface *surface;
    struct wlr_xdg_surface *xdg;
    struct wlr_xwayland_surface *x;
    struct wl_listener map, unmap, commit, destroy, move, resize, maximize, minimize;
    struct wl_listener associate, dissociate, configure;
    uint32_t id, serial, displayed, content;
    bool dirty, hidden, waiting;
    int width, height, ox, oy, density;
};

static struct {
    struct wl_display *display;
    struct wl_event_loop *loop;
    struct wl_event_source *tick;
    struct wlr_output *output;
    struct wlr_xdg_decoration_manager_v1 *decorations;
    struct wlr_seat *seat;
    struct wlr_keyboard keyboard;
    struct wlr_compositor *compositor;
    struct wlr_xwayland *x11;
    struct wl_list views;
    struct wl_listener top, popup, xsurface, xready;
    struct view *active;
    uint32_t next_id;
    int slot, count, client, diagnostics, scale;
    bool use_x, x_ready, pending, stopping, input_blurring;
    uint32_t stop_started;
} server;

static uint32_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec*1000 + t.tv_nsec/1000000);
}

static void listen_to(struct wl_listener *listener, struct wl_signal *signal,
        wl_notify_func_t callback) {
    listener->notify = callback;
    wl_signal_add(signal, listener);
}

static void disconnect(struct wl_listener *listener) {
    if (listener->notify) {
        wl_list_remove(&listener->link);
        listener->notify = NULL;
    }
}

static bool transmit(struct gui_packet p, int fd) {
    p.magic = GUI_MAGIC;
    struct iovec vec = {&p, sizeof(p)};
    struct msghdr h = {.msg_iov = &vec, .msg_iovlen = 1};
    union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } control = {0};
    if (fd >= 0) {
        h.msg_control = control.bytes;
        h.msg_controllen = sizeof(control);
        struct cmsghdr *c = CMSG_FIRSTHDR(&h);
        c->cmsg_len = CMSG_LEN(sizeof(int));
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        memcpy(CMSG_DATA(c), &fd, sizeof(int));
    }
    ssize_t n;
    do { n = sendmsg(GUI_FD, &h, MSG_NOSIGNAL|MSG_DONTWAIT); } while (n < 0 && errno == EINTR);
    if (n == (ssize_t)sizeof(p)) return true;
    // Retriable frames may coalesce. Never get out of sync on lost lifecycle events.
    if ((fd >= 0 || p.type == GUI_COPY_WAIT) && (errno == EAGAIN || errno == ENOBUFS)) return false;
    _exit(0);
}

static void emit(uint32_t type, uint32_t id, int code) {
    transmit((struct gui_packet){.type=type, .id=id, .code=code}, -1);
}

static void fail(int stage) {
    emit(GUI_FAULT, 0, stage);
    _exit(1);
}

static struct view *by_id(uint32_t id) {
    struct view *v;
    wl_list_for_each(v, &server.views, link) if (v->id && v->id == id) return v;
    return NULL;
}

static struct view *for_surface(struct wlr_surface *s) {
    if (!s) return NULL;
    struct view *v;
    wl_list_for_each(v, &server.views, link) if (v->surface == s) return v;
    return NULL;
}

static struct wlr_xdg_toplevel *top(struct view *v) {
    return v && v->xdg && v->xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL ? v->xdg->toplevel : NULL;
}

static struct wlr_xdg_popup *popup(struct view *v) {
    return v && v->xdg && v->xdg->role == WLR_XDG_SURFACE_ROLE_POPUP ? v->xdg->popup : NULL;
}

static void activate(struct view *v, bool active) {
    if (top(v)) wlr_xdg_toplevel_set_activated(top(v), active);
    if (v && v->x && !v->x->override_redirect) wlr_xwayland_surface_activate(v->x, active);
}

static void keyboard(uint32_t code, bool down) {
    struct wlr_keyboard_key_event event = {.time_msec=now_ms(), .keycode=code,
        .update_state=true, .state=down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED};
    wlr_keyboard_notify_key(&server.keyboard, &event);
    wlr_seat_keyboard_notify_key(server.seat, event.time_msec, code, event.state);
    wlr_seat_keyboard_notify_modifiers(server.seat, &server.keyboard.modifiers);
}

#include "input.h"

static void focus(struct view *v) {
    if (v == server.active) {
        server.input_blurring = false;
        return;
    }
    drain_input(true);
    server.input_blurring = false;
    input_leave();
    if (server.active) {
        struct wlr_keyboard *k = &server.keyboard;
        while (k->num_keycodes) keyboard(k->keycodes[k->num_keycodes-1], false);
        activate(server.active, false);
    }
    server.active = v;
    if (v) {
        activate(v, true);
        wlr_seat_keyboard_notify_enter(server.seat, v->surface, NULL, 0, &server.keyboard.modifiers);
        input_enter(v->surface);
    } else {
        wlr_seat_keyboard_notify_clear_focus(server.seat);
        wlr_seat_pointer_notify_clear_focus(server.seat);
    }
}

static void pointer(struct view *v, int x, int y) {
    // Client coordinates refer to the published (shadow-free) window geometry.
    double sx, sy;
    struct wlr_surface *s = wlr_surface_surface_at(v->surface,
        (double)x/v->density + v->ox, (double)y/v->density + v->oy, &sx, &sy);
    if (s) {
        wlr_seat_pointer_notify_enter(server.seat, s, sx, sy);
        wlr_seat_pointer_notify_motion(server.seat, now_ms(), sx, sy);
    } else {
        wlr_seat_pointer_notify_clear_focus(server.seat);
    }
}

// No raw wl_buffer or client-writable file goes to L6. Project the whole
// synchronized surface tree into one bounded, immutable software frame.
struct render {
    pixman_image_t *target;
    struct view *v;
    bool ok;
};

static bool valid_size(int w, int h) {
    return w > 0 && h > 0 && w <= GUI_MAX_SIDE && h <= GUI_MAX_SIDE && w*h <= GUI_MAX_PIXELS;
}

static void draw_surface(struct wlr_surface *surface, int x, int y, void *data) {
    struct render *r = data;
    struct wlr_texture *texture = wlr_surface_get_texture(surface);
    if (!texture) return;
    int width = surface->current.width, height = surface->current.height;
    if (!valid_size(width, height)) return;
    width *= r->v->density; height *= r->v->density;
    int tw = texture->width, th = texture->height;
    if (!valid_size(tw, th) || !valid_size(width, height)) return;
    pixman_image_t *image = pixman_image_create_bits_no_clear(PIXMAN_a8r8g8b8, tw, th, NULL, tw*4);
    if (!image) return;
    struct wlr_texture_read_pixels_options options = {
        .data = pixman_image_get_data(image), .format = DRM_FORMAT_ARGB8888, .stride=tw*4,
    };
    if (wlr_texture_read_pixels(texture, &options)) {
        struct wlr_fbox src;
        wlr_surface_get_buffer_source_box(surface, &src);
        pixman_transform_t trans;
        pixman_transform_init_scale(&trans, pixman_double_to_fixed(src.width / width),
            pixman_double_to_fixed(src.height / height));
        trans.matrix[0][2] = pixman_double_to_fixed(src.x);
        trans.matrix[1][2] = pixman_double_to_fixed(src.y);
        pixman_image_set_transform(image, &trans);
        pixman_image_composite32(PIXMAN_OP_OVER, image, NULL, r->target, 0,0, 0,0,
            (x - r->v->ox) * r->v->density, (y - r->v->oy) * r->v->density, width, height);
        r->ok = true;
    }
    pixman_image_unref(image);
}

static void scan_surface(struct wlr_surface *s, int x, int y, void *data) {
    uint32_t *sum = data;
    *sum = (*sum*33u + s->current.seq)*31u + (uint32_t)x*19u + (uint32_t)y;
}

static void frame_callback(struct wlr_surface *surface, int x, int y, void *data) {
    (void)x; (void)y;
    wlr_surface_send_frame_done(surface, data);
}

static void snapshot(struct view *v) {
    struct wlr_surface *s = v->surface;
    if (!v->id || !s || !s->mapped || v->hidden || v->waiting) return;
    uint32_t sum = 1;
    wlr_surface_for_each_surface(s, scan_surface, &sum);
    if (!v->dirty && sum == v->content) return;
    int width = s->current.width, height = s->current.height;
    struct gui_packet p = {.type=GUI_FRAME, .id=v->id, .serial=v->serial+1};
    struct view *parent = NULL;
    if (v->xdg) {
        const struct wlr_box g = v->xdg->geometry;
        if (valid_size(g.width, g.height)) {
            width = g.width; height = g.height;
            v->ox = g.x; v->oy = g.y;
        }
        if (popup(v)) {
            p.flags |= GUI_POPUP;
            parent = for_surface(popup(v)->parent);
            p.x = popup(v)->current.geometry.x;
            p.y = popup(v)->current.geometry.y;
        } else if (top(v)) {
            if (top(v)->parent) parent = for_surface(top(v)->parent->base->surface);
            struct wlr_xdg_dialog_v1 *dlg = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(top(v));
            if (dlg && dlg->modal && parent) p.flags |= GUI_MODAL;
            struct wlr_xdg_toplevel_state *st = &top(v)->current;
            if (st->min_width && st->min_height && st->max_width == st->min_width &&
                st->max_height == st->min_height) p.flags |= GUI_FIXED;
            if (st->maximized) p.flags |= GUI_MAXIMIZED;
        }
    } else if (v->x) {
        p.flags |= GUI_X11;
        if (v->x->parent) parent = for_surface(v->x->parent->surface);
        if (v->x->override_redirect) {
            if (!parent) parent = server.active;
            if (parent && parent->x && parent != v) {
                p.flags |= GUI_POPUP;
                p.x = v->x->x - parent->x->x;
                p.y = v->x->y - parent->x->y;
            }
        }
        xcb_size_hints_t *h = v->x->size_hints;
        if (h && h->min_width && h->min_height && h->min_width == h->max_width &&
                h->min_height == h->max_height) p.flags |= GUI_FIXED;
    }
    if (parent && parent->id) {
        // An attached frame cannot precede the first valid parent image.
        if (parent == v || !parent->serial) return;
        p.flags |= GUI_HAS_PARENT;
        p.parent = parent->id;
    } else if (p.flags & GUI_POPUP) return;
    if (!valid_size(width, height)) return;
    // XDG geometry is logical. Transfer the true buffer density explicitly,
    // keeping input, clipping, resize and subsurface transforms reciprocal.
    int density = s->current.scale;
    if (density < 1 || density > 3 || !valid_size(width*density,height*density)) density = 1;
    v->density = p.value = density;
    width *= density; height *= density;
    p.width = width; p.height = height;
    size_t length = (size_t)width*height*4;
    int fd = memfd_create("window", MFD_ALLOW_SEALING | MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, length)) fail(17);
    void *dst = mmap(NULL, length, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
    if (dst == MAP_FAILED) fail(18);
    struct render render = {.v=v, .target=pixman_image_create_bits_no_clear(
        PIXMAN_a8r8g8b8, width, height, dst, width*4)};
    if (!render.target) fail(19);
    wlr_surface_for_each_surface(s, draw_surface, &render);
    pixman_image_unref(render.target);
    munmap(dst, length);
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_WRITE|F_SEAL_SEAL) < 0) fail(20);
    if (render.ok && transmit(p, fd)) {
        v->dirty = false; v->content = sum; v->serial = p.serial;
        v->waiting = true;
        v->width = width; v->height = height;
    }
    close(fd);
}

static void map(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, map);
    if (v->id) return;
    if (!++server.next_id) fail(23);
    v->id = server.next_id;
    emit(GUI_MAP, v->id, 0);
    v->displayed = v->serial = 0;
    v->dirty = true;
    v->waiting = v->hidden = false;
    wlr_surface_send_enter(v->surface, server.output);
}

static void gone(struct view *v) {
    if (!v->id) return;
    v->displayed=0;
    if (inputs.owner==v->id) copy_done();
    if (server.active == v) focus(NULL);
    emit(GUI_GONE, v->id, 0);
    v->id = 0;
}

static void unmap(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, unmap);
    gone(v);
}

static void commit(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, commit);
    if (v->xdg && v->xdg->initial_commit) {
        if (top(v)) {
            // Negotiate before the first configure. A client that owns a
            // custom header is still free to render its whole content area.
            struct wlr_xdg_toplevel_decoration_v1 *decoration;
            wl_list_for_each(decoration, &server.decorations->decorations, link) {
                if (decoration->toplevel == top(v))
                    wlr_xdg_toplevel_decoration_v1_set_mode(decoration,
                        WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
            }
            wlr_xdg_toplevel_set_wm_capabilities(top(v),
                WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE|WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE);
            wlr_xdg_toplevel_set_size(top(v), 0, 0);
        } else wlr_xdg_surface_schedule_configure(v->xdg);
    }
    v->dirty = true;
}

static void stop_surface(struct view *v) {
    gone(v);
    disconnect(&v->commit); disconnect(&v->unmap); disconnect(&v->map);
    v->surface = NULL;
}

static void destroy(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, destroy);
    stop_surface(v);
    disconnect(&v->destroy); disconnect(&v->resize); disconnect(&v->move);
    disconnect(&v->maximize); disconnect(&v->minimize);
    disconnect(&v->associate); disconnect(&v->dissociate); disconnect(&v->configure);
    wl_list_remove(&v->link);
    --server.count;
    free(v);
}

static void start_surface(struct view *v, struct wlr_surface *surface) {
    v->surface = surface;
    if (v->xdg) wlr_surface_set_preferred_buffer_scale(surface, server.scale);
    listen_to(&v->map, &surface->events.map, map);
    listen_to(&v->unmap, &surface->events.unmap, unmap);
    listen_to(&v->commit, &surface->events.commit, commit);
    if (surface->mapped) map(&v->map, NULL);
}

static void move_request(struct wl_listener *listener, void *data) {
    struct view *v = wl_container_of(listener, v, move);
    if (top(v) && !wlr_seat_validate_pointer_grab_serial(server.seat, v->surface,
            ((struct wlr_xdg_toplevel_move_event *)data)->serial)) return;
    if (!server.input_blurring && v->id && v == server.active) emit(GUI_MOVE, v->id, 0);
}

static void resize_request(struct wl_listener *listener, void *data) {
    struct view *v = wl_container_of(listener, v, resize);
    if (top(v) && !wlr_seat_validate_pointer_grab_serial(server.seat, v->surface,
            ((struct wlr_xdg_toplevel_resize_event *)data)->serial)) return;
    if (!server.input_blurring && v->id && v == server.active) emit(GUI_RESIZE, v->id, top(v) ?
        ((struct wlr_xdg_toplevel_resize_event *)data)->edges :
        ((struct wlr_xwayland_resize_event *)data)->edges);
}

static void minimize_request(struct wl_listener *listener, void *data) {
    struct view *v = wl_container_of(listener, v, minimize);
    if (v->x && !((struct wlr_xwayland_minimize_event *)data)->minimize) return;
    if (v->id) emit(GUI_MINIMIZE, v->id, 0);
}

static void maximize_request(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, maximize);
    if (v->id) emit(GUI_MAXIMIZE, v->id, top(v) ? top(v)->requested.maximized :
        v->x->maximized_horz && v->x->maximized_vert);
    if (top(v) && v->xdg->initialized) wlr_xdg_surface_schedule_configure(v->xdg);
}

static struct view *new_view(struct wl_signal *signal) {
    if (server.count >= GUI_MAX_WINDOWS) return NULL;
    struct view *v = calloc(1, sizeof(*v));
    if (!v) fail(24);
    ++server.count;
    wl_list_insert(server.views.prev, &v->link);
    listen_to(&v->destroy, signal, destroy);
    return v;
}

static void new_top(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_xdg_toplevel *t = data;
    struct view *v = new_view(&t->events.destroy);
    if (!v) { wlr_xdg_toplevel_send_close(t); return; }
    v->xdg = t->base;
    start_surface(v, t->base->surface);
    listen_to(&v->move, &t->events.request_move, move_request);
    listen_to(&v->resize, &t->events.request_resize, resize_request);
    listen_to(&v->minimize, &t->events.request_minimize, minimize_request);
    listen_to(&v->maximize, &t->events.request_maximize, maximize_request);
}

static void new_popup(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_xdg_popup *p = data;
    struct view *v = new_view(&p->events.destroy);
    if (!v) { wlr_xdg_popup_destroy(p); return; }
    v->xdg = p->base;
    start_surface(v, p->base->surface);
}

static void associate(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, associate);
    start_surface(v, v->x->surface);
}

static void dissociate(struct wl_listener *listener, void *data) {
    (void)data;
    struct view *v = wl_container_of(listener, v, dissociate);
    stop_surface(v);
}

static void xconfigure(struct wl_listener *listener, void *data) {
    struct view *v = wl_container_of(listener, v, configure);
    struct wlr_xwayland_surface_configure_event *e = data;
    if (valid_size(e->width, e->height))
        wlr_xwayland_surface_configure(v->x, e->x, e->y, e->width, e->height);
}

static void new_xsurface(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_xwayland_surface *x = data;
    struct view *v = new_view(&x->events.destroy);
    if (!v) return;
    v->x = x;
    listen_to(&v->associate, &x->events.associate, associate);
    listen_to(&v->dissociate, &x->events.dissociate, dissociate);
    listen_to(&v->configure, &x->events.request_configure, xconfigure);
    listen_to(&v->move, &x->events.request_move, move_request);
    listen_to(&v->resize, &x->events.request_resize, resize_request);
    listen_to(&v->minimize, &x->events.request_minimize, minimize_request);
    listen_to(&v->maximize, &x->events.request_maximize, maximize_request);
    if (x->surface) start_surface(v, x->surface);
}

// Diagnostic codes only. Never forward a URL, title, customer data or arbitrary
// application output to the console. This pipe also keeps stderr off the TTY.
static void diagnostics(void) {
    if (server.diagnostics < 0) return;
    char buf[4097];
    for (int i=0; i<8; ++i) {
        int n = read(server.diagnostics, buf, sizeof(buf)-1);
        if (n <= 0) {
            if (n == 0) { close(server.diagnostics); server.diagnostics = -1; }
            return;
        }
        buf[n] = 0;
        static const char *const reasons[] = {"error while loading shared libraries",
            "could not connect to display", "platform plugin", "Failed to create wl_display",
            "Failed to create OpenGL", "cannot open display", "symbol lookup error",
            "Permission denied", "failed to start message bus", "Illegal instruction",
            "Failed to create a proxy", "cannot open shared object file"};
        for (unsigned j=0; j<sizeof(reasons)/sizeof(*reasons); ++j) {
            if (strcasestr(buf, reasons[j]))
                fprintf(stderr, "Linux diagnostic slot=%d code=%u\n", server.slot, j+1);
        }
    }
}

static void start_client(void) {
    if (server.client > 0) return;
    server.pending = false;
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) fail(25);
    pid_t client = fork();
    if (client < 0) fail(26);
    if (!client) {
        int null = open("/dev/null", O_RDWR);
        if (null < 0 || dup2(null, 0) < 0 || dup2(null, 1) < 0 || dup2(p[1], 2) < 0) _exit(122);
        if (close_range(3, ~0u, 0)) _exit(123);
        signal(SIGPIPE, SIG_DFL);
        setenv("NO_AT_BRIDGE","1",1);
        setenv("GDK_BACKEND","wayland",1);
        if (server.slot!=GUI_WX) setenv("GTK_IM_MODULE","wayland",1);
        if (server.use_x) {
            setenv("DISPLAY", server.x11->display_name, 1);
            setenv("QT_QPA_PLATFORM","xcb",1);
            setenv("XDG_SESSION_TYPE","x11",1);
        } else {
            setenv("QT_QPA_PLATFORM","wayland",1);
        }
        const char *entry = gui_apps[server.slot].entry;
        char target[512];
        if (server.slot>=GUI_USER) {
            // Only the installer can publish this one path. No shell, launcher
            // flags, user-supplied arguments, or expansion of .desktop fields.
            int fd=open(entry,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
            if (fd<0) _exit(126);
            ssize_t n=read(fd,target,sizeof(target)-1);
            close(fd);
            if (n<=5 || n>=(ssize_t)sizeof(target)-1) _exit(126);
            target[n]=0;
            if (strncmp(target,"/app/",5) || strstr(target,"..") ||
                    strspn(target,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._+-")!=(size_t)n)
                _exit(126);
            entry=target;
            setenv("XDG_DATA_DIRS","/app/usr/share:/usr/local/share:/usr/share",1);
            if (!strcmp(entry,"/app/opt/google/chrome/chrome")) {
                execl("/usr/bin/dbus-run-session","dbus-run-session","--",entry,
                      "--ozone-platform=wayland","--disable-gpu","--disable-dev-shm-usage",NULL);
                _exit(127);
            }
        }
#ifdef AIOS_TEST_X11
        if (server.use_x) entry = "/usr/bin/xeyes";
#endif
        execl("/usr/bin/dbus-run-session","dbus-run-session","--",entry,NULL);
        _exit(127);
    }
    close(p[1]);
    if (server.diagnostics >= 0) close(server.diagnostics);
    server.diagnostics = p[0];
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    server.client = client;
    emit(GUI_RUNNING, 0, server.use_x);
}

static void xready(struct wl_listener *listener, void *data) {
    (void)listener; (void)data;
    wlr_xwayland_set_seat(server.x11, server.seat);
    server.x_ready = true;
    if (server.pending) start_client();
}

static void launch(struct gui_packet p) {
    if (server.pending || server.client > 0) return;
    server.scale = p.value >= 150 ? 2 : 1;
    if (valid_size(p.width,p.height)) {
        struct wlr_output_state state;
        wlr_output_state_init(&state);
        wlr_output_state_set_custom_mode(&state, p.width, p.height, 60000);
        wlr_output_state_set_scale(&state, server.scale);
        if (!wlr_output_commit_state(server.output, &state)) fail(29);
        wlr_output_state_finish(&state);
    }
    if (!server.use_x || server.x_ready) {
        start_client();
        return;
    }
    server.pending = true;
    server.x11 = wlr_xwayland_create(server.display, server.compositor, false);
    if (!server.x11) fail(27);
    listen_to(&server.xsurface, &server.x11->events.new_surface, new_xsurface);
    listen_to(&server.xready, &server.x11->events.ready, xready);
}

static void resize(struct view *v, struct gui_packet p) {
    if (!valid_size(p.width, p.height)) return;
    bool maximized = p.flags & GUI_MAXIMIZED;
    if (top(v)) {
        wlr_xdg_toplevel_set_maximized(top(v), maximized);
        wlr_xdg_toplevel_set_size(top(v), p.width/v->density, p.height/v->density);
    } else if (v->x) {
        wlr_xwayland_surface_set_maximized(v->x, maximized, maximized);
        wlr_xwayland_surface_configure(v->x, p.x, p.y, p.width, p.height);
    }
}

#ifdef AIOS_TEST_STALL
#include "../tools/test-linux-stall.h"
#endif

static void handle(struct gui_packet p, const char *text) {
    if (server.stopping) return;
    if (p.type == GUI_TERMINAL_STYLE) {
        if (server.slot!=GUI_TERMINAL || (unsigned)p.code>3 || p.value<10 || p.value>28 ||
                (unsigned)p.x>2) return;
        // Atomic replace prevents partial styles and never touches the PTY.
        char file[]="/run/app/appearance.XXXXXX";
        int fd=mkstemp(file);
        if (fd<0) {emit(GUI_STYLE_SAVED,p.serial,0);return;}
        int ok=dprintf(fd,"%d %d %d\n",p.code,p.value,p.x);
        if (close(fd) || ok<0 || rename(file,"/run/app/appearance")) {
            unlink(file);emit(GUI_STYLE_SAVED,p.serial,0);
        } else emit(GUI_STYLE_SAVED,p.serial,1);
        return;
    }
    if (p.type == GUI_LAUNCH) { launch(p); return; }
    if (p.type == GUI_BLUR) {
        // Stop taking new input immediately. A cold GTK client may still
        // be processing edits that precede an already committed IME string.
        // Let those events finish in order before sending the Wayland leave.
        server.input_blurring = true;
        expire_offer(true);
        wlr_seat_pointer_notify_clear_focus(server.seat);
        drain_input(false);
        if (!ordered.count) focus(NULL);
        return;
    }
    if (p.type == GUI_LEAVE) {
        wlr_seat_pointer_notify_clear_focus(server.seat);
        wlr_seat_pointer_notify_frame(server.seat);
        return;
    }
    struct view *v = by_id(p.id);
    if (!v) return;
    switch (p.type) {
    case GUI_FOCUS:
        if (!popup(v) && !(v->x && v->x->override_redirect)) focus(v);
        break;
    case GUI_SHOWN: {
        if (v->hidden) {
            v->hidden = false; v->dirty = true;
            if (v->x) wlr_xwayland_surface_set_minimized(v->x, false);
        }
        if (v->waiting && p.serial == v->serial) {
            v->waiting = false;
            v->displayed = p.serial;
#ifdef AIOS_TEST_STALL
            test_pause_gtk(v);
#endif
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            wlr_surface_for_each_surface(v->surface, frame_callback, &t);
#ifdef AIOS_TEST_DISCONNECT
            // Disposable GTK probe only. Tear down its first client connection
            // after the first visible frame. Destroying the client invalidates v.
            if (server.slot == GUI_GTK && v->id == 1 && p.serial == 1 && top(v)) {
                wl_client_destroy(wl_resource_get_client(v->surface->resource));
                return;
            }
#endif
        }
        break;
    }
    case GUI_HIDDEN:
        if (server.active == v) focus(NULL);
        v->hidden = true; v->waiting = false;
        break;
    case GUI_CLOSE:
        if (top(v)) wlr_xdg_toplevel_send_close(top(v));
        else if (v->x) wlr_xwayland_surface_close(v->x);
        else if (popup(v)) wlr_xdg_popup_destroy(popup(v));
        break;
    case GUI_CONFIGURE: resize(v, p); break;
    case GUI_COPY:
    case GUI_CUT:
    case GUI_TEXT:
    case GUI_PASTE:
    case GUI_KEY:
        route_input(v,p,text);
        break;
    case GUI_BUTTON:
    case GUI_MOTION:
    case GUI_SCROLL:
        if (p.serial != v->displayed) break;
        if (p.type==GUI_BUTTON) drain_input(true);
        pointer(v, p.x, p.y);
        if (p.type == GUI_BUTTON && (p.code == BTN_LEFT || p.code == BTN_RIGHT))
            wlr_seat_pointer_notify_button(server.seat, now_ms(), p.code,
                p.value ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
        if (p.type == GUI_SCROLL)
            wlr_seat_pointer_notify_axis(server.seat, now_ms(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                -p.value * 15.0, -p.value*120, WL_POINTER_AXIS_SOURCE_WHEEL,
                WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
        wlr_seat_pointer_notify_frame(server.seat);
        break;
    default: break;
    }
}

static int dispatch(int fd, uint32_t mask, void *ctx) {
    (void)ctx;
    if (mask & (WL_EVENT_HANGUP|WL_EVENT_ERROR)) _exit(0);
    for (int i=0; i<64; ++i) {
        struct gui_packet packet;
        char text[GUI_TEXT_LIMIT+1];
        struct iovec parts[] = {{&packet,sizeof(packet)}, {text,GUI_TEXT_LIMIT}};
        struct msghdr msg = {.msg_iov=parts,.msg_iovlen=2};
        ssize_t n = recvmsg(fd, &msg, MSG_DONTWAIT|MSG_TRUNC);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        if (n < (ssize_t)sizeof(packet) || packet.magic != GUI_MAGIC ||
            msg.msg_flags & (MSG_CTRUNC|MSG_TRUNC)) _exit(0);
        if (packet.type==GUI_PASTE || packet.type==GUI_TEXT) {
            if (packet.code<1 || packet.code>GUI_TEXT_LIMIT ||
                n!=(ssize_t)sizeof(packet)+packet.code || memchr(text,0,packet.code)) _exit(0);
            text[packet.code]=0;
        } else if (n!=sizeof(packet)) _exit(0);
        handle(packet,text);
    }
    return 0;
}

// This descriptor is inherited only by the networked WeChat compositor.
// init asks us to close all toplevels before the supervisor unmounts HOME.
static int stop_session(int fd, uint32_t mask, void *ctx) {
    (void)mask; (void)ctx;
    char command;
    if (read(fd, &command, 1) != 1 || command != 1 || server.stopping) return 0;
    server.stopping = true;
    server.stop_started = now_ms();
    struct view *v;
    wl_list_for_each(v, &server.views, link) {
        if (top(v)) wlr_xdg_toplevel_send_close(top(v));
        else if (v->x) wlr_xwayland_surface_close(v->x);
    }
    wl_event_source_timer_update(server.tick, 20);
    return 0;
}

static int tick(void *ctx) {
    (void)ctx;
    diagnostics();
    input_expire();
    drain_input(false);
    if (server.input_blurring && !ordered.count) focus(NULL);
    // Reap helpers adopted by namespace PID 1. When Xwayland is present its
    // launcher belongs to wlroots, so only reap our own direct application.
    for (int i=0; i<32; ++i) {
        if (server.x11 && !server.client) break;
        int status;
        pid_t child = waitpid(server.x11 ? server.client : -1, &status, WNOHANG);
        if (child <= 0) break;
        if (child != server.client) continue;
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        server.client = 0;
        emit(GUI_EXIT, 0, code);
    }
    if (server.stopping) {
        if (!server.client || now_ms()-server.stop_started >= 3500)
            wl_display_terminate(server.display);
        else wl_event_source_timer_update(server.tick, 50);
        return 0;
    }
    struct view *v;
    wl_list_for_each(v, &server.views, link) snapshot(v);
    wl_event_source_timer_update(server.tick, server.client || server.count ? 25 : 150);
    return 0;
}

static void seat_init(void) {
    server.seat = wlr_seat_create(server.display, "seat0");
    if (!server.seat) fail(10);
    static const struct wlr_keyboard_impl impl = {.name="aios-keyboard"};
    wlr_keyboard_init(&server.keyboard, &impl, "AIOS");
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!ctx) fail(11);
    struct xkb_keymap *map = xkb_keymap_new_from_names(ctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!map || !wlr_keyboard_set_keymap(&server.keyboard, map)) fail(12);
    xkb_keymap_unref(map);
    xkb_context_unref(ctx);
    wlr_keyboard_set_repeat_info(&server.keyboard, 25, 500);
    wlr_seat_set_keyboard(server.seat, &server.keyboard);
    wlr_seat_set_capabilities(server.seat, WL_SEAT_CAPABILITY_POINTER|WL_SEAT_CAPABILITY_KEYBOARD);
}

int main(int argc, char **argv) {
    if (argc != 2 || !getuid() || getpid() != 1) return 1;
    while (server.slot < GUI_COUNT && strcmp(argv[1], gui_apps[server.slot].key)) ++server.slot;
    if (server.slot == GUI_COUNT || getuid() != gui_apps[server.slot].uid ||
            fcntl(GUI_FD, F_SETFD, FD_CLOEXEC) < 0) return 1;
    if (prctl(PR_SET_DUMPABLE,0,0,0,0)) return 1;
    server.diagnostics = -1;
#ifdef AIOS_TEST_X11
    server.use_x = server.slot == GUI_GTK;
#endif
    signal(SIGPIPE, SIG_IGN);
    wl_list_init(&server.views);
    server.display = wl_display_create();
    if (!server.display) fail(1);
    server.loop = wl_display_get_event_loop(server.display);
    struct wlr_backend *backend = wlr_headless_backend_create(server.loop);
    struct wlr_renderer *renderer = wlr_pixman_renderer_create();
    if (!backend || !renderer || !wlr_renderer_init_wl_display(renderer, server.display)) fail(2);
    struct wlr_allocator *allocator = wlr_allocator_autocreate(backend, renderer);
    if (!allocator) fail(3);
    server.compositor = wlr_compositor_create(server.display, 6, renderer);
    wlr_subcompositor_create(server.display);
    wlr_data_device_manager_create(server.display);
    wlr_xdg_wm_dialog_v1_create(server.display, 1);
    struct wlr_xdg_shell *shell = wlr_xdg_shell_create(server.display, 6);
    server.decorations = wlr_xdg_decoration_manager_v1_create(server.display);
    if (!shell || !server.compositor || !server.decorations) fail(4);
    listen_to(&server.top, &shell->events.new_toplevel, new_top);
    listen_to(&server.popup, &shell->events.new_popup, new_popup);
    seat_init();
    input_init();
    const char *name = wl_display_add_socket_auto(server.display);
    if (!name || setenv("WAYLAND_DISPLAY", name, 1)) fail(5);
    if (!wlr_backend_start(backend)) fail(6);
    server.output = wlr_headless_add_output(backend, 1920, 1080);
    if (!server.output || !wlr_output_init_render(server.output, allocator, renderer)) fail(7);
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    if (!wlr_output_commit_state(server.output, &state)) fail(8);
    wlr_output_state_finish(&state);
    wlr_output_create_global(server.output, server.display);
    if (!wl_event_loop_add_fd(server.loop, GUI_FD, WL_EVENT_READABLE, dispatch, NULL)) fail(9);
    if (getenv("AIOS_SESSION_STOP")) {
        if (fcntl(GUI_SHUTDOWN_FD, F_SETFD, FD_CLOEXEC) < 0 ||
                !wl_event_loop_add_fd(server.loop, GUI_SHUTDOWN_FD, WL_EVENT_READABLE, stop_session, NULL))
            fail(28);
        unsetenv("AIOS_SESSION_STOP");
    }
    server.tick = wl_event_loop_add_timer(server.loop, tick, NULL);
    if (!server.tick) fail(13);
    wl_event_source_timer_update(server.tick, 50);
    emit(GUI_READY, 0, server.slot);
    wl_display_run(server.display);
    return 0;
}
