#!/bin/bash
# Build the read-only WebKit partition. No host partition or user disk is used.
set -euo pipefail
# Keep the existing compiler and WebKit trees reusable across media changes.
lock=$(grep -vE '^[mt] ' project/orbit/packages.lock | sha256sum | cut -d' ' -f1)
if [[ ! -f .unpacked ]] || [[ $(cat .unpacked) != "$lock" ]]; then
    test ! -d runtime && test ! -d sysroot || { echo "Use a fresh Orbit build directory for a dependency change."; exit 1; }
    python3 project/orbit/packages.py
    echo "$lock" >.unpacked
fi
stage=$(mktemp -d "$PWD/orbit-disk.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
root=$stage/root
cp -a --reflink=auto runtime/. "$root"
font_sha=f5dc28a754e17327d99f0a612134d92c8dd6187314ae967cb77f25df60860139
font=archive/$font_sha.deb
mkdir -p archive "$root/etc/ssl/certs"
if ! test -f "$font"; then
    curl -fsSL --retry 3 https://deb.debian.org/debian/pool/main/f/fonts-noto-cjk/fonts-noto-cjk_20240730+repack1-1_all.deb -o "$font.part"
    echo "$font_sha  $font.part" | sha256sum -c -
    mv "$font.part" "$font"
fi
echo "$font_sha  $font" | sha256sum -c -
dpkg-deb --fsys-tarfile "$font" | tar xf - -C "$root" \
    ./usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc \
    ./usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc \
    ./usr/share/doc/fonts-noto-cjk/copyright
# In public mode the launcher bind-mounts the Buildroot trust bundle here.
touch "$root/etc/ssl/certs/ca-certificates.crt"
[[ -e $root/bin ]] || ln -s usr/bin "$root/bin"
mkdir -p "$root"/{dev/shm,dev/snd,proc,run/orbit,run/orbit-pids,tmp,sys,usr/bin,etc}
touch "$root"/dev/{null,zero,urandom,random,full,tty} "$root"/usr/bin/web-runtime
printf 'root:x:0:0:root:/:/bin/false\nweb:x:1002:1000:Web:/tmp/home:/bin/false\n' > "$root/etc/passwd"
printf 'root:x:0:\naios:x:1000:web\n' > "$root/etc/group"
printf '127.0.0.1 localhost\n' >"$root/etc/hosts"
printf 'f58e0688f4b943499d4ad92d9cd12a04\n' >"$root/etc/machine-id"
lib=$root/usr/lib/aarch64-linux-gnu
if [[ -d $root/usr/share/glib-2.0/schemas ]]; then
    "$lib/ld-linux-aarch64.so.1" --library-path "$lib" "$root/usr/bin/glib-compile-schemas" "$root/usr/share/glib-2.0/schemas"
fi
python3 project/orbit/packages.py --media "$stage/media" "$stage/test"
bash project/orbit/media.sh "$stage"
mkdir -p export
disk=$stage/web.img
truncate -s 896M "$disk"
uuid=cc42634d-81a3-451c-85ec-b9b4e773179a
E2FSPROGS_FAKE_TIME=1797811200 /usr/sbin/mke2fs -q -t ext4 -O ^has_journal -U "$uuid" -L ORBITWEB -d "$root" \
    -E hash_seed="$uuid",lazy_itable_init=0 "$disk"
/usr/sbin/e2fsck -fn "$disk"
mv "$disk" export/web.img
sha256sum project/orbit/packages.lock | cut -d' ' -f1 >.media-image
