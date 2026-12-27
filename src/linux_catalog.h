#pragma once

// Image-local installation records. Only the launcher can turn an entry into
// an executable. Neither DesktopSlot nor a Linux client can register commands.
enum gui_slot {GUI_WX, GUI_GTK, GUI_COUNT};
struct gui_install {
    const char *key, *label, *entry, *user;
    unsigned uid;
};
static const struct gui_install gui_apps[GUI_COUNT] = {
    {"wechat", "微信", "/usr/bin/wechat", "wx", 1010},
    {"gtk", "GTK 示例", "/usr/bin/gtk3-widget-factory", "gtk", 1011},
};
