#!/usr/bin/env bash
# Fails if a baseline program (tools/bench: udp_mmsg, tcp_framed) depends on the library: it may include no header of
# include/mdp but histogram.h (the estimator of the percentiles, a value type), see the staged copy of the headers only, link
# nothing of libmdp, and call no function of namespace mdp but the histogram's. The baselines are what MDP is measured against.
set -euo pipefail
cd "$(dirname "$0")/.."
rc=0
fail() { echo "check_baselines: $*" >&2; rc=1; }

# 1. includes
bad=$(grep -rnE '#[[:space:]]*include[[:space:]]*[<"]mdp/' tools/bench --include='*.cc' --include='*.h' | grep -v 'mdp/histogram.h' || true)
[ -z "$bad" ] || fail "includes a library header other than mdp/histogram.h:"$'\n'"$bad"
bad=$(grep -rnE '#[[:space:]]*include[[:space:]]*"(\.\./)*(src/mdp|include/mdp)' tools/bench || true)
[ -z "$bad" ] || fail "includes the library's own sources:"$'\n'"$bad"

# 2. the namespace: mdp:: appears only as mdp::histogram
bad=$(grep -rnoE 'mdp::[A-Za-z_]+' tools/bench --include='*.cc' --include='*.h' | grep -vE 'mdp::histogram$' || true)
[ -z "$bad" ] || fail "uses the library's namespace beyond histogram:"$'\n'"$bad"

# 3. the build: the staged headers only, and the link line names no libmdp
[ -f build/build.ninja ] || { echo "check_baselines: build/build.ninja missing (build first)" >&2; exit 2; }
for exe in udp_mmsg tcp_framed; do
    cmds=$(ninja -C build -t commands "tools/bench/$exe")
    if grep -qE 'libmdp(\.so|\.a)|src/mdp/' <<<"$cmds"; then
        fail "$exe links or compiles against the library"
    fi
    root=$PWD
    for d in $(grep -oE '(^| )-I[^ ]+' <<<"$cmds" | sed -E 's/^ ?-I//' | sort -u); do
        case "$d" in /*) ;; *) d=$(cd build && realpath -m "$d") ;; esac
        case "$d" in
            "$root/build/include"|"$root/build/tools/bench"*|"$root/tools/bench"*|"$root/build/src/peer"*|"$root/src/peer"*) ;;
            *) fail "$exe is compiled with -I$d" ;;
        esac
    done
    if [ -f "build/tools/bench/$exe" ] && ldd "build/tools/bench/$exe" | grep -q libmdp; then
        fail "$exe is linked with libmdp"
    fi
done
[ $rc -eq 0 ] && echo "check_baselines: ok"
exit $rc
