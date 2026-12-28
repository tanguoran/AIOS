/* GTK 3 module for the Windows QEMU window only. The guest owns text
 * conversion. A host IME may otherwise consume Shift before GTK receives
 * the physical key. No keyboard listener, layout change or input capture. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <imm.h>
#include <wchar.h>

static BOOL CALLBACK detach_ime(HWND window, LPARAM found) {
    wchar_t name[64];
    if (!IsWindowVisible(window) || !GetClassNameW(window, name, 64) ||
        wcscmp(name, L"gdkWindowToplevel") != 0)
        return TRUE;

    if (ImmAssociateContextEx(window, NULL, 0)) {
        ImmAssociateContextEx(window, NULL, IACE_CHILDREN);
        *(BOOL *)found = TRUE;
    }
    return TRUE;
}

static int on_startup(void *unused) {
    (void)unused;
    static unsigned attempts;
    BOOL found = FALSE;
    EnumThreadWindows(GetCurrentThreadId(), detach_ime, (LPARAM)&found);
    return !found && ++attempts < 100;
}

/* GTK already created its hidden windows by the time it loads modules.
 * Wait for the visible toplevel on this GUI thread. GLib is supplied by
 * the same QEMU package as GTK. Never look up or load a DLL from disk. */
__declspec(dllexport) void gtk_module_init(int *argc, char ***argv) {
    (void)argc;
    (void)argv;
    typedef unsigned (*Timeout)(unsigned, int (*)(void *), void *);
    HMODULE glib = GetModuleHandleW(L"libglib-2.0-0.dll");
    if (!glib) return;
    Timeout schedule = (Timeout)(void *)GetProcAddress(glib, "g_timeout_add");
    if (schedule) schedule(50, on_startup, NULL);
}
