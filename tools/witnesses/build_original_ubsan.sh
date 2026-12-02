#!/usr/bin/env bash
# Builds the original (tag mdp-original) with UndefinedBehaviorSanitizer into
# build/original/build-ubsan (git-ignored); prints the path of its mdp_peer.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
"$root/tools/build_original.sh" >/dev/null
wt="$root/build/original"
if [ ! -f "$wt/build-ubsan/build.ninja" ]; then
    meson setup "$wt/build-ubsan" "$wt" -Db_sanitize=undefined -Db_lundef=false >&2
fi
ninja -C "$wt/build-ubsan" >&2
echo "$wt/build-ubsan/src/peer/mdp_peer"
