#!/bin/bash
# Use the same upstream archive and SHA-256 as Buildroot's json-for-modern-cpp.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .cache
archive=.cache/json-3.12.0.tar.gz
digest=4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187
if [[ ! -f $archive ]]; then
    curl -fsSL --retry 2 https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.12.0 -o "$archive.tmp"
    echo "$digest  $archive.tmp" | shasum -a 256 -c -
    mv "$archive.tmp" "$archive"
fi
echo "$digest  $archive" | shasum -a 256 -c -
mkdir -p .cache/json
tar -xf "$archive" -C .cache/json --strip-components 1 json-3.12.0/include
