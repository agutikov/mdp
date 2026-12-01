#!/usr/bin/env bash
# Builds the preserved original implementation (git tag mdp-original) in a
# worktree under build/original and prints the path of its mdp_peer.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
wt="$root/build/original"
if [ ! -e "$wt/.git" ]; then
    git -C "$root" worktree add --detach "$wt" mdp-original >&2
fi
if [ ! -f "$wt/build/build.ninja" ]; then
    meson setup "$wt/build" "$wt" >&2
fi
ninja -C "$wt/build" >&2
echo "$wt/build/src/peer/mdp_peer"
