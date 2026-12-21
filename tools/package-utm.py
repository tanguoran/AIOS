"""Export an ARM64 Cloud VM, or a separate offline Canvas Protocol VM."""
import argparse
import os
from pathlib import Path
import plistlib
import tempfile
import uuid

from data_disk import check_disk, provision, verified

drives = {"Image": "LinuxKernel", "rootfs.cpio.gz": "LinuxInitrd"}
args = "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init loglevel=6 aios.canvas=protocol video=1280x800-32"


def identifier():
    return str(uuid.uuid4()).upper()


def configuration(title, cloud):
    network = []
    if cloud:
        # UTM 5.0.9 maps isolation to vmnet's isolated=on in Shared mode.
        # Emulated + restrict=on would also disable outbound Internet access.
        network.append({"Mode": "Shared", "Hardware": "virtio-net-pci",
                        "MacAddress": "02:" + os.urandom(5).hex(":").upper(),
                        "IsolateFromHost": True, "PortForward": []})
    boot = args + (" aios.net=1" if cloud else "")
    return {
        "Backend": "QEMU", "ConfigurationVersion": 4,
        "Information": {"Name": title, "UUID": identifier(), "IconCustom": False},
        "System": {
            "Architecture": "aarch64", "Target": "virt", "CPU": "default",
            "CPUCount": 2, "MemorySize": 768, "JITCacheSize": 0,
            "CPUFlagsAdd": [], "CPUFlagsRemove": [], "ForceMulticore": False,
        },
        "QEMU": {
            "Hypervisor": True, "UEFIBoot": False, "DebugLog": False,
            "RNGDevice": cloud, "BalloonDevice": False, "TPMDevice": False,
            "RTCLocalTime": False, "PS2Controller": False, "MemoryLock": False,
            "AdditionalArguments": [f'-append "{boot}"'],
        },
        "Input": {"UsbBusSupport": "3.0", "UsbSharing": False, "MaximumUsbShare": 0},
        "Sharing": {"DirectoryShareMode": "None", "DirectoryShareReadOnly": True,
                    "ClipboardSharing": False},
        "Display": [{"Hardware": "virtio-gpu-pci", "DynamicResolution": False,
                     "UpscalingFilter": "Linear", "DownscalingFilter": "Linear",
                     "NativeResolution": False}], "Network": network, "Sound": [],
        "Serial": [{"Mode": "Terminal", "Target": "Auto",
                    "Terminal": {"Font": "Menlo", "FontSize": 15, "CursorBlink": True}}]
                  + ([{"Mode": "Ptty", "Target": "Auto"}] if cloud else []),
        "Drive": [{"ImageName": name, "ImageType": kind, "Identifier": identifier(),
                   "Interface": "None", "InterfaceVersion": 1, "ReadOnly": True}
                  for name, kind in drives.items()] + [
            {"ImageName": "objects.img", "ImageType": "Disk", "Identifier": identifier(),
             "Interface": "VirtIO", "InterfaceVersion": 1, "ReadOnly": False}
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", action="store_true",
                        help="create a new offline Protocol bundle without replacing an existing VM")
    cloud = not parser.parse_args().offline
    bundle = Path("out/AIOS-Cloud.utm" if cloud else "out/AIOS-Protocol.utm")
    title = "AIOS Cloud" if cloud else "AIOS Canvas Protocol"
    config = bundle / "config.plist"
    data = bundle / "Data"
    # Never follow a bundle or Data alias into a previous VM.
    if bundle.is_symlink() or data.is_symlink() or config.is_symlink():
        raise SystemExit("Refusing to update a linked UTM bundle, configuration or Data directory.")
    if not cloud and bundle.exists():
        raise SystemExit("Existing offline VM left untouched.")
    contents = {name: verified(name) for name in drives}
    if bundle.exists():
        # Preserve the registered VM's UUID and any edits made in UTM.
        existing = plistlib.loads(config.read_bytes())
        if existing["Information"]["Name"] != title:
            raise SystemExit("Unexpected UTM name. Leaving the bundle untouched.")
        expected = {**drives, "objects.img": "Disk"}
        if {item.get("ImageName"): item["ImageType"] for item in existing["Drive"]} != expected:
            raise SystemExit("Unexpected UTM drives. Leaving the bundle untouched.")
        if not (data / "objects.img").is_file():
            raise SystemExit("Existing VM is missing its data disk. Restore it before updating.")
        check_disk(data / "objects.img")
    else:
        data.mkdir(parents=True)
        provision(data / "objects.img")
        config.write_bytes(plistlib.dumps(configuration(title, cloud)))
    for name, content in contents.items():
        with tempfile.NamedTemporaryFile(dir=data, delete=False) as tmp:
            tmp.write(content)
        os.replace(tmp.name, data / name)
    print(bundle.resolve())


if __name__ == "__main__":
    main()
