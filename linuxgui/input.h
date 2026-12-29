// Private to bridge.c. One seat, one trusted Canvas channel, one isolated
// Linux application. No application may query the compositor's clipboard.
#pragma once

static struct {
    struct wlr_text_input_manager_v3 *manager;
    struct wl_listener create, selection;
    int request, fd;
    uint32_t start, owner;
    struct wl_event_source *reader;
    size_t size;
    char text[GUI_TEXT_LIMIT+1];
} inputs = {.fd=-1};

static const char *const formats[] = {
    "text/plain;charset=utf-8", "text/plain;charset=UTF-8", "UTF8_STRING", "text/plain", NULL
};

static bool same_client(struct wlr_text_input_v3 *t, struct wlr_surface *s) {
    return t->seat==server.seat && s &&
        wl_resource_get_client(t->resource)==wl_resource_get_client(s->resource);
}
static void copy_done(void);
static void input_enter(struct wlr_surface *s) {
    if (!inputs.reader) copy_done();
    struct wlr_text_input_v3 *t;
    wl_list_for_each(t,&inputs.manager->text_inputs,link)
        if (same_client(t,s) && t->focused_surface!=s) wlr_text_input_v3_send_enter(t,s);
}
static void input_created(struct wl_listener *l,void *data) {
    (void)l;
    struct wlr_text_input_v3 *t=data;
    if (!server.input_blurring && server.active && same_client(t,server.active->surface))
        wlr_text_input_v3_send_enter(t,server.active->surface);
}

static void copy_done(void) {
    if (inputs.reader) wl_event_source_remove(inputs.reader);
    if (inputs.fd>=0) close(inputs.fd);
    inputs.reader=NULL; inputs.fd=-1; inputs.request=0; inputs.size=0;
    memset(inputs.text,0,sizeof(inputs.text));
}

// Wayland sources supply their selection asynchronously. Bound size and
// lifetime, never wait for another client on the Wayland event thread.
static int read_copy(int fd,uint32_t mask,void *ctx) {
    (void)ctx;
    while (inputs.request && inputs.size<=GUI_TEXT_LIMIT) {
        ssize_t n=read(fd,inputs.text+inputs.size,sizeof(inputs.text)-inputs.size);
        if (n>0) {inputs.size+=(size_t)n; continue;}
        if (n<0 && errno==EINTR) continue;
        if (n<0 && errno==EAGAIN && !(mask&(WL_EVENT_HANGUP|WL_EVENT_ERROR))) return 0;
        if (n==0 && inputs.size && now_ms()-inputs.start<1500 && !memchr(inputs.text,0,inputs.size)) {
            struct gui_packet p={.magic=GUI_MAGIC,.type=GUI_SELECTION,.id=inputs.owner,
                .code=(int)inputs.size,.value=inputs.request};
            struct iovec vec[]={{&p,sizeof(p)},{inputs.text,inputs.size}};
            struct msghdr msg={.msg_iov=vec,.msg_iovlen=2};
            // Dropping a clipboard reply must not break the window channel.
            sendmsg(GUI_FD,&msg,MSG_DONTWAIT|MSG_NOSIGNAL);
        }
        break;
    }
    copy_done();
    return 0;
}
static void requested_selection(struct wl_listener *l,void *data) {
    (void)l;
    struct wlr_seat_request_set_selection_event *ev=data;
    struct wlr_data_source *src=ev->source;
    // wlroots validates the client's serial. The ordinary app-local
    // selection is independent of permission to export it to Canvas.
    wlr_seat_set_selection(server.seat,src,ev->serial);
    // The source can arrive just after the user has switched to Canvas.
    // Keep the original per-application ticket only while its view exists.
    if (!src || !inputs.request || inputs.reader || !by_id(inputs.owner) ||
        (server.active && inputs.owner!=server.active->id) || now_ms()-inputs.start>=1500 ||
        src!=server.seat->selection_source) return;
    const char *match=NULL;
    for (int i=0;formats[i]&&!match;++i) {
        char **mime;
        wl_array_for_each(mime,&src->mime_types)
            if (!strcmp(*mime,formats[i])) {match=*mime; break;}
    }
    if (!match) return;
    int pipefd[2];
    if (pipe2(pipefd,O_CLOEXEC|O_NONBLOCK)) return;
    inputs.fd=pipefd[0];
    inputs.reader=wl_event_loop_add_fd(server.loop,inputs.fd,WL_EVENT_READABLE,read_copy,NULL);
    if (!inputs.reader) {close(pipefd[1]);copy_done();return;}
    wlr_data_source_send(src,match,pipefd[1]);
}

// A short-lived data offer is created only by the user's paste, or as a
// fallback for clients lacking text-input-v3. It is revoked on blur.
struct paste_offer {
    struct wlr_data_source base;
    uint32_t owner,start;
    size_t size, sent;
    struct wl_event_source *writer;
    int fd;
    char data[GUI_TEXT_LIMIT];
};
static bool paste_current(const struct paste_offer *o) {
    return server.active && server.active->id==o->owner && now_ms()-o->start<1600 &&
           server.seat->selection_source==&o->base;
}
static void paste_close(struct paste_offer *o) {
    if (o->writer) wl_event_source_remove(o->writer);
    o->writer=NULL;
    if (o->fd>=0) close(o->fd);
    o->fd=-1;
}
// A 16 KiB selection can exceed the receiving pipe's capacity. Continue
// partial writes only for this live offer, without blocking the compositor.
static int write_paste(int fd,uint32_t mask,void *ctx) {
    struct paste_offer *o=ctx;
    if (!(mask&(WL_EVENT_HANGUP|WL_EVENT_ERROR)) && paste_current(o)) {
        while (o->sent<o->size) {
            ssize_t n=write(fd,o->data+o->sent,o->size-o->sent);
            if (n>0) {o->sent+=(size_t)n;continue;}
            if (n<0 && errno==EINTR) continue;
            if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) {
                if (!o->writer)
                    o->writer=wl_event_loop_add_fd(server.loop,fd,WL_EVENT_WRITABLE,write_paste,o);
                if (o->writer) return 0;
            }
            break;
        }
    }
    paste_close(o);
    return 0;
}
static void paste_send(struct wlr_data_source *src,const char *mime,int fd) {
    struct paste_offer *o=wl_container_of(src,o,base);
    if (o->fd<0 && paste_current(o)) {
        for (int i=0;formats[i];++i) if (!strcmp(mime,formats[i])) {
            const int flags=fcntl(fd,F_GETFL);
            if (flags>=0 && fcntl(fd,F_SETFL,flags|O_NONBLOCK)!=-1) {
                o->fd=fd;o->sent=0;
                write_paste(fd,WL_EVENT_WRITABLE,o);
                return;
            }
            break;
        }
    }
    close(fd);
}
static void paste_destroy(struct wlr_data_source *src) {
    struct paste_offer *o=wl_container_of(src,o,base);
    paste_close(o);
    memset(o->data,0,sizeof(o->data));
    free(o);
}
static const struct wlr_data_source_impl offer_impl={.send=paste_send,.destroy=paste_destroy};

static void expire_offer(bool force) {
    struct wlr_data_source *src=server.seat->selection_source;
    if (!src || src->impl!=&offer_impl) return;
    struct paste_offer *o=wl_container_of(src,o,base);
    if (force || now_ms()-o->start>=1600)
        wlr_seat_set_selection(server.seat,NULL,wl_display_next_serial(server.display));
}
static void input_expire(void) {
    if (inputs.request && now_ms()-inputs.start>=1500) copy_done();
    expire_offer(false);
}
static void input_leave(void) {
    struct wlr_text_input_v3 *t;
    wl_list_for_each(t,&inputs.manager->text_inputs,link)
        if (t->focused_surface) wlr_text_input_v3_send_leave(t);
    // Revoke incoming paste immediately. A user-requested outgoing copy
    // can finish until the next focus, window destruction or timeout.
    expire_offer(true);
}

// Independent app compositors may have missed a lock key while unfocused.
// Reconcile the XKB state without manufacturing a press in the new window.
static void sync_locks(unsigned flags) {
    struct wlr_keyboard *k=&server.keyboard;
    struct wlr_keyboard_modifiers mods=k->modifiers;
    uint32_t locked=mods.locked;
    const char *names[]={XKB_MOD_NAME_CAPS,XKB_MOD_NAME_NUM};
    const unsigned bits[]={GUI_CAPS,GUI_NUM};
    for (unsigned i=0;i<2;++i) {
        xkb_mod_index_t index=xkb_keymap_mod_get_index(k->keymap,names[i]);
        if (index>=32) continue;
        if (flags&bits[i]) locked|=1u<<index;
        else locked&=~(1u<<index);
    }
    if (locked!=mods.locked) {
        wlr_keyboard_notify_modifiers(k,mods.depressed,mods.latched,locked,mods.group);
        wlr_seat_keyboard_notify_modifiers(server.seat,&k->modifiers);
    }
}

// Route exactly one standard clipboard accelerator. The physical Ctrl may
// already be held and its matching real release must remain effective.
static void accelerator(uint32_t code) {
    bool ctrl=false,shift=false;
    for (size_t i=0;i<server.keyboard.num_keycodes;++i) {
        uint32_t key=server.keyboard.keycodes[i];
        if (key==KEY_LEFTCTRL||key==KEY_RIGHTCTRL) ctrl=true;
        if (key==KEY_LEFTSHIFT||key==KEY_RIGHTSHIFT) shift=true;
    }
    if (server.slot==GUI_TERMINAL) {
        if (!shift) keyboard(KEY_LEFTSHIFT,true);
        if (!ctrl) keyboard(KEY_LEFTCTRL,true);
        keyboard(code,true); keyboard(code,false);
        if (!ctrl) keyboard(KEY_LEFTCTRL,false);
        if (!shift) keyboard(KEY_LEFTSHIFT,false);
        return;
    }
    if (shift && !ctrl && (code==KEY_V || code==KEY_X)) {
        uint32_t shortcut=code==KEY_V?KEY_INSERT:KEY_DELETE;
        keyboard(shortcut,true); keyboard(shortcut,false);
        return;
    }
    if (!ctrl) keyboard(KEY_LEFTCTRL,true);
    keyboard(code,true); keyboard(code,false);
    if (!ctrl) keyboard(KEY_LEFTCTRL,false);
}
static struct wlr_text_input_v3 *active_input(struct view *v) {
    struct wlr_text_input_v3 *t;
    wl_list_for_each(t,&inputs.manager->text_inputs,link)
        if (t->current_enabled && t->focused_surface==v->surface &&
            same_client(t,v->surface)) return t;
    return NULL;
}
static void input_event(struct view *v,struct gui_packet p,const char *text) {
    if (p.type==GUI_COPY||p.type==GUI_CUT) {
        if (p.value<=0) return;
        copy_done();
        inputs.start=now_ms();inputs.owner=v->id;inputs.request=p.value;
        accelerator(p.type==GUI_COPY?KEY_C:KEY_X);
        return;
    }
    // Committed composition and an explicit Paste have different semantics.
    // GTK's v3 IM context can discard a commit during a Ctrl chord. Let
    // the editor handle real paste, including its own selection and undo.
    if (p.type==GUI_TEXT) {
        struct wlr_text_input_v3 *t=active_input(v);
        if (t) {
            wlr_text_input_v3_send_commit_string(t,text);
            wlr_text_input_v3_send_done(t);
            return;
        }
    }
    // No new clipboard offers after Canvas moved the focus elsewhere.
    if (server.input_blurring) return;
    struct paste_offer *o=calloc(1,sizeof(*o));
    if (!o) return;
    o->fd=-1;
    wlr_data_source_init(&o->base,&offer_impl);
    o->owner=v->id;o->start=now_ms();o->size=(size_t)p.code;
    memcpy(o->data,text,o->size);
    for (int i=0;formats[i];++i) {
        char **slot=wl_array_add(&o->base.mime_types,sizeof(*slot));
        if (!slot || !(*slot=strdup(formats[i]))) {
            wlr_data_source_destroy(&o->base);return;
        }
    }
    wlr_seat_set_selection(server.seat,&o->base,wl_display_next_serial(server.display));
    accelerator(KEY_V);
}

// An application can queue wl_keyboard events for its UI loop yet apply
// text-input-v3 commits during Wayland dispatch. In particular a preceding
// Ctrl+A and ordinary letters may overwrite a new composition on a busy
// client. Only when a commit would overtake a pending edit, wait for its
// text-input state to advance. Never block frame acknowledgements, pointer
// motion, other clients, or the Wayland event thread on a client response.
#define INPUT_QUEUE 64
static struct {
    uint32_t owner, serial, since, queued;
    size_t head, count;
    struct {struct gui_packet packet; char *text;} entries[INPUT_QUEUE];
} ordered;

static bool waiting_for_edit(struct view *v) {
    if (!v || v->id!=ordered.owner) return false;
    // Slow first-frame font rendering under emulation can take several
    // seconds. Bound the whole queue, including when more keys arrive.
    uint32_t now=now_ms();
    if (now-ordered.since>=GUI_EDIT_WAIT_MS ||
        (ordered.count && now-ordered.queued>=GUI_EDIT_WAIT_MS)) return false;
    struct wlr_text_input_v3 *t=active_input(v);
    return t && t->current_serial==ordered.serial;
}
static void send_input(struct view *v,struct gui_packet p,const char *text) {
    if (p.type!=GUI_KEY) {
        input_event(v,p,text);
        return;
    }
    if (p.code<=0 || p.code>KEY_MAX || p.flags&~(GUI_CAPS|GUI_NUM)) return;
    if (p.code!=KEY_CAPSLOCK && p.code!=KEY_NUMLOCK) sync_locks(p.flags);
    if (p.value && ((p.code>=KEY_1 && p.code<=KEY_BACKSPACE) ||
        (p.code>=KEY_Q && p.code<=KEY_ENTER) || (p.code>=KEY_A && p.code<=KEY_GRAVE) ||
        (p.code>=KEY_BACKSLASH && p.code<=KEY_SLASH) || p.code==KEY_SPACE ||
        p.code==KEY_DELETE || (p.code>=KEY_HOME && p.code<=KEY_PAGEDOWN))) {
        struct wlr_text_input_v3 *t=active_input(v);
        ordered.owner=t?v->id:0;
        ordered.serial=t?t->current_serial:0;
        ordered.since=now_ms();
    }
    keyboard(p.code,p.value);
}
static void drain_input(bool finish) {
    while (ordered.count) {
        size_t i=ordered.head;
        struct gui_packet p=ordered.entries[i].packet;
        struct view *v=server.active;
        if (v && v->id==p.id && !v->hidden && v->displayed && !server.stopping) {
            if (!finish && p.type==GUI_TEXT && waiting_for_edit(v)) break;
            send_input(v,p,ordered.entries[i].text);
        }
        free(ordered.entries[i].text);
        ordered.entries[i].text=NULL;
        ordered.head=(i+1)%INPUT_QUEUE;
        --ordered.count;
    }
    if (finish) ordered.owner=0;
}
static void route_input(struct view *v,struct gui_packet p,const char *text) {
    if (server.input_blurring || server.active!=v || v->hidden || !v->displayed) return;
    drain_input(ordered.count==INPUT_QUEUE);
    if (!ordered.count && (p.type!=GUI_TEXT || !waiting_for_edit(v))) {
        send_input(v,p,text);
        return;
    }
    const size_t i=(ordered.head+ordered.count)%INPUT_QUEUE;
    if (p.type==GUI_TEXT || p.type==GUI_PASTE) {
        ordered.entries[i].text=strdup(text);
        if (!ordered.entries[i].text) {
            drain_input(true);
            send_input(v,p,text);
            return;
        }
    }
    if (!ordered.count) ordered.queued=now_ms();
    if (p.type==GUI_COPY || p.type==GUI_CUT) {
        // Canvas starts its ticket on the user's gesture. Allow only this
        // queued copy to wait for older edits. The app still gets 1.5 s.
        uint32_t elapsed=now_ms()-ordered.queued;
        if (elapsed<GUI_EDIT_WAIT_MS)
            transmit((struct gui_packet){.type=GUI_COPY_WAIT,.id=p.id,.value=p.value,
                     .code=(int)(GUI_EDIT_WAIT_MS-elapsed)},-1);
    }
    ordered.entries[i].packet=p;
    ++ordered.count;
}

static void input_init(void) {
    inputs.manager=wlr_text_input_manager_v3_create(server.display);
    if (!inputs.manager) fail(14);
    listen_to(&inputs.create,&inputs.manager->events.new_text_input,input_created);
    listen_to(&inputs.selection,&server.seat->events.request_set_selection,requested_selection);
}
