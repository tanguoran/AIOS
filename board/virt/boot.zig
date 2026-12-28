//! Minimal UEFI removable-media entry point. Boot only the Linux EFI stub
//! beside this loader, with the command line fixed by the disk builder.
//! Firmware supplies device paths, file I/O and the memory map.
const std = @import("std");
const efi = std.os.uefi;
const utf16 = std.unicode.utf8ToUtf16LeStringLiteral;

fn protocol(comptime T: type, handle: efi.Handle) ?*T {
    var value: ?*anyopaque = null;
    const boot = efi.system_table.boot_services orelse return null;
    if (boot.handleProtocol(handle, &T.guid, &value) != .success) return null;
    return @ptrCast(@alignCast(value orelse return null));
}

fn run() efi.Status {
    const boot = efi.system_table.boot_services orelse return .unsupported;
    _ = boot.setWatchdogTimer(0, 0, 0, null);
    const own = protocol(efi.protocol.LoadedImage, efi.handle) orelse return .load_error;
    const disk = own.device_handle orelse return .not_found;
    const path = protocol(efi.protocol.DevicePath, disk) orelse return .not_found;
    const kernel = path.create_file_device_path(efi.pool_allocator, utf16("\\LINUX.EFI")) catch return .out_of_resources;
    var child: ?efi.Handle = null;
    const status = boot.loadImage(false, efi.handle, kernel, null, 0, &child);
    if (status != .success) return status;
    const handle = child orelse return .load_error;
    const image = protocol(efi.protocol.LoadedImage, handle) orelse return .load_error;
    comptime { @setEvalBranchQuota(20000); }
    const args = comptime utf16("initrd=\\INITRD " ++ @embedFile("cmdline"));
    image.load_options = @ptrCast(@constCast(args));
    image.load_options_size = 2 * (args.len + 1);
    return boot.startImage(handle, null, null);
}

pub fn main() efi.Status {
    if (efi.system_table.con_out) |out| _ = out.outputString(utf16("AIOS  /  Living Canvas\r\n"));
    const status = run();
    if (efi.system_table.con_out) |out| _ = out.outputString(utf16("AIOS could not start Linux from this disk.\r\n"));
    return status;
}
