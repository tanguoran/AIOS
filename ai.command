#!/bin/sh
# Stable entry point for both Finder and Terminal.
set -eu
cd -P "$(dirname "$0")"
exec python3 -B tools/ai_start.py "$@"
