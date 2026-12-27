#pragma once
#include <stdint.h>
#include "linux_catalog.h"

// Internal Canvas <-> compositor channel. Never exposed to Linux applications.
// Each end has a fixed peer and application, selected by the boot supervisor.
#define GUI_FIRST 28
#define GUI_FD 3
#define GUI_SHUTDOWN_FD 4
#define GUI_MAX_WINDOWS 16
#define GUI_MAX_SIDE 4096
#define GUI_MAX_PIXELS (4096 * 2160)
#define GUI_MAGIC 0x41494702u
enum gui_type {
    GUI_READY=1, GUI_FRAME, GUI_GONE, GUI_EXIT, GUI_FAULT, GUI_RUNNING,
    GUI_MOVE, GUI_RESIZE, GUI_MINIMIZE, GUI_MAXIMIZE, GUI_MAP,
    GUI_LAUNCH=32, GUI_FOCUS, GUI_BLUR, GUI_CONFIGURE, GUI_CLOSE, GUI_MOTION,
    GUI_BUTTON, GUI_SCROLL, GUI_KEY, GUI_HIDDEN, GUI_SHOWN, GUI_LEAVE
};
enum gui_flag {
    GUI_POPUP=1, GUI_FIXED=2, GUI_X11=4, GUI_MAXIMIZED=8, GUI_HAS_PARENT=16, GUI_MODAL=32
};
// GUI_FRAME transfers exactly one immutable, tightly packed premultiplied
// ARGB8888 memfd. All other packets carry zero descriptors and no strings.
struct gui_packet {
    uint32_t magic, type, id, parent, flags, serial;
    int32_t x, y, width, height, code, value;
};
