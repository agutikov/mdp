#!/usr/bin/env bash
# Builds the original (tag mdp-original) with AddressSanitizer and libstdc++
# assertions into build/original/build-asan (git-ignored); prints the path of
# its mdp_peer. Run tools/build_original.sh first or let this script do it.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
"$root/tools/build_original.sh" >/dev/null
wt="$root/build/original"
if [ ! -f "$wt/build-asan/build.ninja" ]; then
    meson setup "$wt/build-asan" "$wt" -Db_sanitize=address -Db_lundef=false \
        -Dcpp_args=-D_GLIBCXX_ASSERTIONS >&2
fi
ninja -C "$wt/build-asan" >&2
echo "$wt/build-asan/src/peer/mdp_peer"
