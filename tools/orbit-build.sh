#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="$PWD/.cache/lima/bin:$PATH"
test -x .cache/lima/bin/limactl
if [[ $(limactl list aios-build --format '{{.Status}}') != Running ]]; then
    limactl start -y aios-build
fi
orbit_builder() { limactl shell --workdir / aios-build -- bash -ec "$1"; }
mkdir -p build/logs out/orbit
COPYFILE_DISABLE=1 tar --no-xattrs --exclude='._*' --exclude=.DS_Store -cf - \
    src/{*.cpp,*.hpp,*.h} tools/sqlite_source.py \
    tools/cross/{voice.py,mandarin.py,voice_mandarin.cpp,voice-arm64.lock,compile_guest.py,orbit_web.py,orbit_deps.py,orbit_root.py,image.py} \
    orbit/{*.cpp,*.hpp,*.sh,*.py,Build.mk,packages.lock} |
    orbit_builder 'cd ~/aios; mkdir -p orbit-build/project; cd orbit-build
        exec 8>.build.lock; flock -n 8
        tar xf - -C project
        bash project/orbit/image.sh' 2>&1 | tee build/logs/orbit-build.log
want=$(awk '$2=="web.img" {print $1}' build/logs/orbit-build.log | tail -1)
parts="Image rootfs.cpio.gz SHA256SUMS linux.config packages.lock rootfs.list"
if [[ ! -f out/orbit/web.img || $(shasum -a 256 out/orbit/web.img | awk '{print $1}') != "$want" ]]; then
    parts="$parts web.img"
fi
stage=$(mktemp -d out/.orbit.XXXXXXXX)
trap 'rm -rf "$stage"' EXIT
orbit_builder "cd ~/aios/orbit-build/export; tar cf - $parts" | tar xf - -C "$stage"
for part in $parts; do
    if [[ $part != SHA256SUMS ]]; then
        (cd "$stage"; grep "  $part\$" SHA256SUMS | shasum -a 256 -c -)
    fi
done
mv "$stage"/* out/orbit/
(cd out/orbit; shasum -a 256 -c SHA256SUMS)
