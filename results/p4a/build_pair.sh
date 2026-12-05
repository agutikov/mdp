#!/usr/bin/env bash
# build_pair.sh REF_COMMIT NEW_COMMIT: two clean clones of this repository, each at one commit, each built by its own
# tools/bench_build.sh (the benchmark build type, release), with the test peer of the invariance harness beside mdp_peer.
# They go to build/p4a/ref and build/p4a/new (git-ignored); a clone names its build: the runner's --repo reads the commit
# and the dirty flag there.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -eq 2 ] || { echo "usage: $0 REF_COMMIT NEW_COMMIT" >&2; exit 2; }
for pair in "ref $1" "new $2"; do
    read -r name commit <<<"$pair"
    full=$(git -C "$root" rev-parse --verify "$commit^{commit}")
    dir="$root/build/p4a/$name"
    [ -d "$dir/.git" ] || git clone -q --no-checkout "$root" "$dir"
    git -C "$dir" fetch -q "$root" "$full"
    git -C "$dir" checkout -q --detach "$full"
    "$dir/tools/bench_build.sh" >/dev/null
    ninja -C "$dir/build/bench-release" tests/helper_peer >/dev/null
    [ -z "$(git -C "$dir" status --porcelain --untracked-files=no)" ] || { echo "$dir: tracked files differ" >&2; exit 1; }
    echo "$name $full $dir/build/bench-release"
done
