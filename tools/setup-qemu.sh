#!/bin/sh
# Install a project-local QEMU entry point on Apple Silicon.
set -eu

cd "$(dirname "$0")/.."
if [ "$(uname -s)-$(uname -m)" != Darwin-arm64 ]; then
    echo "This QEMU adapter requires macOS on Apple Silicon." >&2
    exit 1
fi

mkdir -p .cache/qemu/bin
qemu="$PWD/.cache/qemu/bin/qemu-system-aarch64"
candidate="$qemu.$$"
trap 'unlink "$candidate" 2>/dev/null || true' EXIT

if command -v qemu-system-aarch64 >/dev/null; then
    # Resolve relative PATH entries and avoid pointing at our own symlink.
    system_qemu=$(python3 -c 'import os, shutil; print(os.path.realpath(shutil.which("qemu-system-aarch64")))')
    if [ "$system_qemu" != "$qemu" ]; then
        ln -s "$system_qemu" "$candidate"
    fi
fi

if [ ! -x "$candidate" ]; then
    utm=${UTM_APP:-/Applications/UTM.app}
    frameworks="$utm/Contents/Frameworks"
    if [ ! -d "$frameworks/qemu-aarch64-softmmu.framework" ]; then
        echo "Install QEMU on PATH or set UTM_APP to the absolute path of UTM.app." >&2
        exit 1
    fi
    printf 'Using UTM at %s, version ' "$utm"
    /usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$utm/Contents/Info.plist"

    # UTM exposes the QEMU lifecycle in a framework. Only use the headless loop.
    cc -std=c11 -Wall -Werror -F "$frameworks" -Xlinker -rpath -Xlinker "$frameworks" \
        -framework qemu-aarch64-softmmu -o "$candidate" -x c - <<'C'
void qemu_init(int argc, char **argv);
int qemu_main_loop(void);
void qemu_cleanup(int status);

int main(int argc, char **argv)
{
    qemu_init(argc, argv);
    int status = qemu_main_loop();
    qemu_cleanup(status);
    return status;
}
C
    cat > .cache/qemu/hvf.plist <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict><key>com.apple.security.hypervisor</key><true/></dict>
</plist>
PLIST
    codesign --force --sign - --entitlements .cache/qemu/hvf.plist "$candidate"
fi

# Exercise HVF initialization without booting a guest or attaching any disk.
"$candidate" --version
"$candidate" -machine virt,accel=hvf -cpu host -m 256 -nodefaults \
    -display none -S -qmp stdio > .cache/qemu/preflight.log <<'QMP'
{"execute":"qmp_capabilities"}
{"execute":"query-status"}
{"execute":"quit"}
QMP
grep -q '"prelaunch"' .cache/qemu/preflight.log
mv -f "$candidate" "$qemu"
