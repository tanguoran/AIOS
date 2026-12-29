#pragma once
#include <stdint.h>
#include "linux_catalog.h"

// Internal Canvas <-> compositor channel. Never exposed to Linux applications.
// Each end has a fixed peer and application, selected by the boot supervisor.
#define GUI_FIRST 28
#define GUI_INSTALLER_FD (GUI_FIRST+GUI_COUNT)
#define GUI_FD 3
#define GUI_SHUTDOWN_FD 4
#define GUI_MAX_WINDOWS 16
#define GUI_MAX_SIDE 4096
#define GUI_MAX_PIXELS (4096 * 2160)
#define GUI_MAGIC 0x41494703u
#define GUI_TEXT_LIMIT 16384
#define GUI_EDIT_WAIT_MS 4000
enum gui_type {
    GUI_READY=1, GUI_FRAME, GUI_GONE, GUI_EXIT, GUI_FAULT, GUI_RUNNING,
    GUI_MOVE, GUI_RESIZE, GUI_MINIMIZE, GUI_MAXIMIZE, GUI_MAP, GUI_SELECTION, GUI_COPY_WAIT, GUI_STYLE_SAVED,
    GUI_LAUNCH=32, GUI_FOCUS, GUI_BLUR, GUI_CONFIGURE, GUI_CLOSE, GUI_MOTION,
    GUI_BUTTON, GUI_SCROLL, GUI_KEY, GUI_HIDDEN, GUI_SHOWN, GUI_LEAVE,
    GUI_TEXT, GUI_PASTE, GUI_COPY, GUI_CUT, GUI_TERMINAL_STYLE
};
// Only GUI_KEY uses these flags, on the private command channel.
enum gui_locks { GUI_CAPS=1, GUI_NUM=2 };
enum gui_flag {
    GUI_POPUP=1, GUI_FIXED=2, GUI_X11=4, GUI_MAXIMIZED=8, GUI_HAS_PARENT=16, GUI_MODAL=32
};
// GUI_FRAME transfers exactly one immutable, tightly packed premultiplied
// ARGB8888 memfd. All other packets carry zero descriptors. Only TEXT,
// PASTE and SELECTION append exactly 'code' bytes of plain UTF-8 to this
// fixed header. COPY / CUT and their SELECTION carry a one-use 'value'.
// COPY_WAIT carries that same value and the remaining edit wait (ms) in
// code. No payload, no new permission, and at most one wait per request.
struct gui_packet {
    uint32_t magic, type, id, parent, flags, serial;
    int32_t x, y, width, height, code, value;
};
