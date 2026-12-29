"""Virtual hardware shared by the desktop launcher and the firmware tests."""
import os
import plistlib
import uuid

if __package__:
    from . import vm
else:
    import vm


def app_nics(restrict=False):
    # Each unprivileged app gets only its dedicated outbound adapter.
    for slot in range(2, 9):
        user = f"user,id=client{slot},ipv6=off,"
        if restrict:
            user += "restrict=on,"
        yield "-netdev", user + "net=10.73.0.0/24,host=10.73.0.2,dns=10.73.0.3"
        yield "-device", f"virtio-net-pci,netdev=client{slot},mac=52:54:00:77:58:{slot:02x},romfile="


def qemu(arch, accel, disk, fw, nvram=None, *, apps=True, test=False, usb=False):
    """Return option/value pairs. Firmware, one writable disk, no host injection."""
    arm = arch == "aarch64"
    if arch not in ("aarch64", "x86_64") or (arm and accel != "tcg"):
        raise ValueError(arch)
    cpu = "cortex-a72" if arm else "qemu64,-svm" if "whpx" in accel else "max"
    yield "-machine", ("virt" if arm else "q35") + ",accel=" + accel
    yield "-cpu", cpu
    yield "-m", "4096"
    yield "-smp", "4"
    yield "-drive", "if=none,id=system,format=qcow2,file=" + str(disk).replace(",", ",,")
    yield "-device", "virtio-blk-pci,drive=system,bootindex=1"
    yield "-device", "virtio-rng-pci"
    if usb:
        yield "-device", "virtio-gpu-pci"
        yield "-device", "qemu-xhci"
        yield "-device", "usb-tablet"
        yield "-device", "usb-kbd"
    else:
        yield "-device", "virtio-gpu-pci,xres=1440,yres=900"
        yield "-device", "virtio-tablet-pci"
        yield "-device", "virtio-keyboard-pci"
    yield "-audiodev", ("none" if test else vm.VOICE_AUDIO) + ",id=sound"
    yield "-device", "virtio-sound-pci,audiodev=sound,streams=3"
    yield "-netdev", "user,id=nat,ipv6=off"
    yield "-device", "virtio-net-pci,netdev=nat,romfile="
    if arm and not usb:
        yield "-bios", str(fw)
    else:
        if not nvram:
            raise ValueError("Missing UEFI variable store")
        for slot, (part, ro) in enumerate(((fw, "readonly=on,"), (nvram, ""))):
            yield "-drive", f"if=pflash,format=raw,unit={slot},{ro}file=" + str(part).replace(",", ",,")
    if apps:
        yield from app_nics(restrict=test)
    for dev in ("blk", "rng", "sound", "net"):
        yield "-global", f"virtio-{dev}-pci.ioeventfd=off"


def windows(arch, disk, module_sha):
    arm = arch == "aarch64"
    exe = f"qemu-system-{arch}.exe"
    fw = f"edk2-{arch}-code.fd"
    runtime = qemu(arch, "tcg" if arm else "whpx:tcg", disk, "%FIRMWARE%", "AIOS-vars.fd")
    options = " ^\n".join(f'    {flag} "{value}"' for flag, value in runtime)
    # Paths must stay quoted even in a directory with spaces, '&' or '()'.
    # GTK interprets semicolons as a module search list.
    text = rf"""@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
title AIOS 0.0.7 Preview 1
set "EXE="
if defined AIOS_QEMU_DIR set "EXE=%AIOS_QEMU_DIR%\{exe}"
if not defined EXE if exist "%ProgramFiles%\qemu\{exe}" set "EXE=%ProgramFiles%\qemu\{exe}"
if not defined EXE for %%I in ({exe}) do set "EXE=%%~$PATH:I"
if not exist "%EXE%" goto missing
for %%I in ("%EXE%") do set "FIRMWARE=%%~dpIshare\{fw}"
if not exist "%FIRMWARE%" goto missing
if not exist "{disk}" goto incomplete
if not exist "aios-gtk-keyboard.dll" goto incomplete
"%SystemRoot%\System32\certutil.exe" -hashfile "aios-gtk-keyboard.dll" SHA256 | "%SystemRoot%\System32\findstr.exe" /i /x "{module_sha}" >nul || goto incomplete
set "GTK3_MODULES=%CD%\aios-gtk-keyboard.dll"
if not "%GTK3_MODULES:;=%"=="%GTK3_MODULES%" goto patherror
set "FIRMWARE=%FIRMWARE:,=,,%"
echo Starting AIOS. Shut down from the top right of the desktop before closing QEMU.
"%EXE%" -name "AIOS Preview 1 ({arch})" -nodefaults -monitor none -serial null -display gtk,zoom-to-fit=on ^
{options}
if errorlevel 1 goto failed
exit /b 0

:missing
echo Install 64-bit QEMU with GTK and UEFI firmware. For a custom install,
echo set AIOS_QEMU_DIR to the folder containing {exe}.
goto help
:patherror
echo Please move the extracted VM to a path without a semicolon.
goto help
:incomplete
echo The disk or keyboard module is missing or damaged. Extract the ZIP into a new folder.
goto help
:failed
echo AIOS stopped with an error. Check the message above.
:help
echo Open START-HERE.txt for help. Keep the current disk for your files.
pause
exit /b 1
"""
    return text.replace("\n", "\r\n").encode("ascii")


def utm(disk):
    """A new bundle. Never import the identity, drives or ports of a daily VM."""
    def identifier():
        return str(uuid.uuid4()).upper()
    # Let UTM connect the guest sound device to its SPICE backend.
    # Forcing CoreAudio here silently disables microphone capture.
    extra = [flag + " " + value for flag, value in app_nics()]
    profile = {
        "Backend": "QEMU", "ConfigurationVersion": 4,
        "Information": {"Name": "AIOS Preview 1", "UUID": identifier(), "IconCustom": False},
        "System": {
            "Architecture": "aarch64", "Target": "virt", "CPU": "default",
            "CPUCount": 4, "MemorySize": 4096, "JITCacheSize": 0,
            "CPUFlagsAdd": [], "CPUFlagsRemove": [], "ForceMulticore": False,
        },
        "QEMU": {
            "Hypervisor": True, "UEFIBoot": True, "DebugLog": False, "RNGDevice": True,
            "BalloonDevice": False, "TPMDevice": False, "RTCLocalTime": False,
            "PS2Controller": False, "MemoryLock": False, "AdditionalArguments": extra,
        },
        "Input": {"UsbBusSupport": "3.0", "UsbSharing": False, "MaximumUsbShare": 0},
        "Sharing": {"DirectoryShareMode": "None", "DirectoryShareReadOnly": True, "ClipboardSharing": False},
        "Display": [{"Hardware": "virtio-gpu-pci", "DynamicResolution": False, "NativeResolution": False,
                     "UpscalingFilter": "Linear", "DownscalingFilter": "Linear"}],
        "Network": [{"Mode": "Shared", "Hardware": "virtio-net-pci",
                     "MacAddress": "02:" + os.urandom(5).hex(":").upper(),
                     "IsolateFromHost": True, "PortForward": []}],
        "Sound": [{"Hardware": "virtio-sound-pci"}], "Serial": [{"Mode": "Ptty", "Target": "Auto"}],
        "Drive": [{"ImageName": disk, "ImageType": "Disk", "Identifier": identifier(),
                   "Interface": "VirtIO", "InterfaceVersion": 1, "ReadOnly": False}],
    }
    return plistlib.dumps(profile)
