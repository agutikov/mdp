#!/usr/bin/env bash
# Runs every finding witness against the original build and compares stdout with
# its expected.txt. Not part of the gate (needs loopback traffic and takes a
# while). Usage: tools/witnesses/run_all.sh [F-001 F-005 ...]
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
"$here/../build_original.sh" >/dev/null
"$here/build_original_asan.sh" >/dev/null 2>&1
ids=("$@")
[ ${#ids[@]} -eq 0 ] && ids=($(cd "$here" && ls -d F-* | sort))
rc=0
for f in "${ids[@]}"; do
    out=$(mktemp)
    timeout 120 "$here/$f/run.sh" >"$out" 2>/dev/null
    if diff -u "$here/$f/expected.txt" "$out" >/dev/null; then
        echo "$f: ok"
    else
        echo "$f: DIFFERS from expected.txt"
        diff -u "$here/$f/expected.txt" "$out" | head -20
        rc=1
    fi
    rm -f "$out"
done
exit $rc
