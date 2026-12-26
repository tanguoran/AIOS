#!/bin/bash
# Run from the project root. No macOS directories are mounted into the VM.
set -euo pipefail
cd "$(dirname "$0")/.."
source tools/versions.sh
export PATH="$PWD/.cache/lima/bin:$PATH"
vm=aios-build
mkdir -p .cache build/logs

fetch() {
    local file=".cache/$1" digest=$2 url=$3
    if [[ ! -f "$file" ]]; then
        curl -fL --retry 3 --connect-timeout 20 "$url" -o "$file.part"
        echo "$digest  $file.part" | shasum -a 256 -c -
        mv "$file.part" "$file"
    fi
    echo "$digest  $file" | shasum -a 256 -c -
}

guest() {
    limactl shell --workdir / "$vm" -- "$@"
}

start_vm() {
    local dir="${LIMA_HOME:-$HOME/.lima}/$vm"
    if [[ -f "$dir/lima.yaml" ]]; then
        # Do not provision another project's instance with the same name.
        grep -Fq "$PWD/.cache/debian.qcow2" "$dir/lima.yaml" || {
            echo "Unrelated Lima instance: $vm. Use a separate LIMA_HOME." >&2
            exit 1
        }
        if [[ "$(limactl list "$vm" --format '{{.Status}}')" != Running ]]; then
            limactl start -y "$vm"
        fi
    else
        fetch debian.qcow2 "$DEBIAN_SHA" \
            "https://cloud.debian.org/images/cloud/bookworm/$DEBIAN_BUILD/debian-12-genericcloud-arm64-$DEBIAN_BUILD.qcow2"
        cat > ".cache/$vm.yaml" <<YAML
vmType: vz
arch: aarch64
cpus: 10
memory: 12GiB
disk: 45GiB
images:
- location: $(python3 -c 'import json, os; print(json.dumps(os.path.abspath(".cache/debian.qcow2"), ensure_ascii=False))')
  arch: aarch64
  digest: sha256:$DEBIAN_SHA
mounts: []
containerd:
  system: false
  user: false
ssh:
  loadDotSSHPubKeys: false
portForwards:
- guestPortRange: [1, 65535]
  ignore: true
YAML
        limactl start -y ".cache/$vm.yaml"
    fi
}

setup() {
    tools/setup-qemu.sh
    fetch lima.tgz "$LIMA_SHA" \
        "https://github.com/lima-vm/lima/releases/download/v$LIMA_VERSION/lima-$LIMA_VERSION-Darwin-arm64.tar.gz"
    mkdir -p .cache/lima
    if [[ ! -x .cache/lima/bin/limactl ]] || [[ "$(limactl --version)" != "limactl version $LIMA_VERSION" ]]; then
        tar xzf .cache/lima.tgz -C .cache/lima
    fi
    limactl --version
    fetch br.tar.xz "$BR_SHA" "https://buildroot.org/downloads/buildroot-$BR_VERSION.tar.xz"
    start_vm
    guest sudo sh -ec '
        apt-get update
        DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
            build-essential bash bc bison flex perl rsync file cpio unzip wget curl \
            ca-certificates python3 git libssl-dev libncurses-dev gawk bzip2 xz-utils \
            patch gzip tar zstd device-tree-compiler e2fsprogs
    '
    guest bash -ec '
        mkdir -p ~/aios/{dl,external}
        cd ~/aios
        if [[ ! -d br ]]; then
            tree=$(mktemp -d br.XXXXXX)
            tar xJf - -C "$tree" --strip-components=1
            mv "$tree" br
        else
            cat >/dev/null
        fi
        grep -Fxq "export BR2_VERSION := $1" br/Makefile || {
            echo "Unexpected Buildroot version in builder" >&2
            exit 1
        }
        printf "%s\n" "$1" >.ready
    ' bash "$BR_VERSION" <.cache/br.tar.xz
}

build() {
    if [[ ! -x .cache/lima/bin/limactl || ! -x .cache/qemu/bin/qemu-system-aarch64 ]]; then
        setup
    else
        start_vm
        if ! guest bash -c 'grep -Fxq "$1" ~/aios/.ready' bash "$BR_VERSION"; then
            setup
        fi
    fi
    fetch ffmpeg.whl "$FFMPEG_SHA" "$FFMPEG_URL"
    mkdir -p build/native-assets
    clang++ -std=c++17 -O2 tools/type-atlas.mm -framework Foundation -framework CoreText -framework CoreGraphics -o build/type-atlas
    # Common simplified Chinese plus punctuation for dynamic model output.
    python3 -c 'print("".join(bytes([a,b]).decode("gb2312","ignore") for a in [161,163,*range(176,248)] for b in range(161,255)))' >build/native-assets/han.txt
    build/type-atlas build/native-assets/type.bin
    python3 tools/prepare-media.py
    python3 tools/sqlite_source.py .cache/sqlite
    # Only public project inputs cross into the isolated build environment.
    COPYFILE_DISABLE=1 tar --no-xattrs --exclude='._*' --exclude=.DS_Store -cf - Config.in external.desc external.mk configs board package \
        src/{*.cpp,*.hpp,stb_image.h,Makefile} .cache/sqlite/{sqlite3.c,sqlite3.h} \
        build/native-assets/{media.bin,type.bin} tools/build-linux.sh | \
        guest bash -ec '
            cd ~/aios
            incoming=$(mktemp -d incoming.XXXXXX)
            trap "rm -rf -- $incoming" EXIT
            tar xf - -C "$incoming"
            bash "$incoming/tools/build-linux.sh"
        '
    local tmp
    mkdir -p out
    tmp=$(mktemp -d out/.images.XXXXXX)
    guest bash -ec 'cd ~/aios/export; tar cf - *' | tar xf - -C "$tmp"
    (cd "$tmp"; shasum -a 256 -c SHA256SUMS)
    python3 tools/check-image.py "$tmp"
    mkdir -p out/images
    mv "$tmp"/* out/images/
    rmdir "$tmp"
    touch out/images/.built
}

case "${1:-}" in
    setup) setup 2>&1 | tee build/logs/setup.log ;;
    build) build 2>&1 | tee build/logs/build.log ;;
    *) echo "Usage: $0 setup|build" >&2; exit 2 ;;
esac
