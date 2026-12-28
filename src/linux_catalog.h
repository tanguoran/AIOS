#pragma once

// Image-local installation records. Only the launcher can turn an entry into
// an executable. Neither DesktopSlot nor a Linux client can register commands.
enum gui_slot {GUI_WX, GUI_GTK, GUI_TERMINAL, GUI_USER, GUI_COUNT=GUI_USER+6};
struct gui_install {
    const char *key, *label, *entry, *user;
    unsigned uid;
};
static const struct gui_install gui_apps[GUI_COUNT] = {
    {"wechat", "微信", "/usr/bin/wechat", "wx", 1010},
    {"gtk", "GTK 示例", "/usr/bin/gtk3-widget-factory", "gtk", 1011},
    {"terminal", "终端", "/usr/bin/aios-terminal", "terminal", 1012},
    // The installer publishes an immutable entry below /app for each slot.
    // No command or directory passes through the Dock or its saved pins.
    {"app0", "Linux 1", "/app/.entry", "app0", 1013},
    {"app1", "Linux 2", "/app/.entry", "app1", 1014},
    {"app2", "Linux 3", "/app/.entry", "app2", 1015},
    {"app3", "Linux 4", "/app/.entry", "app3", 1016},
    {"app4", "Linux 5", "/app/.entry", "app4", 1017},
    {"app5", "Linux 6", "/app/.entry", "app5", 1018},
};
