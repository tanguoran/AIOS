"""Exercise the actual QEMU GTK build without capturing any keyboard events."""
import os
import subprocess
import sys
import time
import unittest
import uuid

if __package__:
    from . import vm
else:
    import vm


def probe():
    # A fresh child owns all GUI state. Never switch the interactive desktop.
    import ctypes as c
    from ctypes import wintypes as w

    user = c.WinDLL("user32", use_last_error=True)
    imm = c.WinDLL("imm32", use_last_error=True)
    kernel = c.WinDLL("kernel32", use_last_error=True)
    user.CreateDesktopW.restype = user.GetThreadDesktop.restype = w.HANDLE
    user.CreateWindowExW.restype = w.HWND
    imm.ImmGetContext.restype = w.HANDLE
    name = "AIOS-Keyboard-" + uuid.uuid4().hex
    desktop_all, uoi_name = 0x01ff, 2
    desk = w.HANDLE(user.CreateDesktopW(name, None, None, 0, desktop_all, None))
    if not desk or not user.SetThreadDesktop(desk):
        raise c.WinError(c.get_last_error())
    current = w.HANDLE(user.GetThreadDesktop(kernel.GetCurrentThreadId()))
    title = c.create_unicode_buffer(260)
    needed = w.DWORD()
    if (not user.GetUserObjectInformationW(current, uoi_name, title, c.sizeof(title), c.byref(needed))
            or title.value != name):
        raise RuntimeError("Test desktop is not isolated")

    def associated(hwnd):
        context = w.HANDLE(imm.ImmGetContext(hwnd))
        if context:
            imm.ImmReleaseContext(hwnd, context)
        return bool(context)

    # Same toolkit and module path as the launcher, no virtual disk or key.
    with os.add_dll_directory(str(QEMU)):
        gtk = c.CDLL(str(QEMU / "libgtk-3-0.dll"))
        gdk = c.CDLL(str(QEMU / "libgdk-3-0.dll"))
        glib = c.CDLL(str(QEMU / "libglib-2.0-0.dll"))
        gtk.gtk_window_new.restype = gtk.gtk_widget_get_window.restype = w.HANDLE
        gdk.gdk_win32_window_get_handle.restype = w.HWND
        if not gtk.gtk_init_check(None, None):
            raise RuntimeError("GTK failed to start")
        window = w.HANDLE(gtk.gtk_window_new(0))
        gtk.gtk_widget_realize(window)
        surface = w.HANDLE(gtk.gtk_widget_get_window(window))
        target = w.HWND(gdk.gdk_win32_window_get_handle(surface))
        # A visible sibling must keep its IME. A child of the GTK window
        # must follow that window even if it has its own input context.
        visible, popup, child_style = 0x10000000, 0x80000000, 0x40000000
        other = w.HWND(user.CreateWindowExW(0, "STATIC", "", visible | popup,
                                           0, 0, 40, 40, None, None, None, None))
        child = w.HWND(user.CreateWindowExW(0, "STATIC", "", visible | child_style,
                                           0, 0, 20, 20, target, None, None, None))
        if not target or not other or not child:
            raise c.WinError(c.get_last_error())
        try:
            if not associated(target) or not associated(other):
                return 77  # No host IME to exercise on this Windows setup.
            gtk.gtk_widget_show(window)
            deadline = time.monotonic() + 2
            while associated(target) or associated(child):
                if time.monotonic() >= deadline:
                    raise RuntimeError("GTK window still has a host input context")
                glib.g_main_context_iteration(None, False)
                time.sleep(.005)
            if not associated(other):
                raise RuntimeError("An unrelated window lost its input context")
        finally:
            user.DestroyWindow(other)
            gtk.gtk_widget_destroy(window)
    return 0


QEMU = vm.PROJECT / ".cache/win/qemu"


@unittest.skipUnless(os.name == "nt" and (QEMU / "libgtk-3-0.dll").is_file(), "Windows QEMU GTK required")
class KeyboardModule(unittest.TestCase):
    def test_graphical_window_owns_the_guest_keyboard(self):
        for arch in vm.ARCHES:
            for orbit in (True, False):
                try:
                    root = vm.folder(arch, orbit)
                except FileNotFoundError:
                    continue
                env = vm.guest_environment(["-kernel", root / "Image", "-display", "gtk"])
                if not env:
                    continue
                result = subprocess.run([sys.executable, "-B", __file__, "--probe"], env=env, timeout=20)
                if result.returncode == 77:
                    self.skipTest("Windows has no active IME association")
                self.assertEqual(result.returncode, 0)
                return  # Both targets use the same Windows module.
        self.skipTest("Build an AIOS image with the keyboard module first")


if __name__ == "__main__":
    if sys.argv[1:] == ["--probe"]:
        sys.exit(probe())
    unittest.main()
