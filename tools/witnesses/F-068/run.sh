#!/usr/bin/env bash
# F-068 witness (against the current tree): mdp_peer cannot write the files of --json, --verdicts and --summary-csv
# (their directory does not exist), says nothing and exits 0; the same for --csv is refused with status 2. PEER names the
# mdp_peer (default build/src/peer/mdp_peer, which must be built); takes about 4 s.
# Fixed: expected.txt records the behaviour with the fix.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f068.XXXXXX)
trap 'rm -rf "$d"' EXIT
gone=$d/no-such-directory
common=(--listen 127.0.0.1:0 --duration 1s --quiet --log-level error)
for flag in --json --verdicts --summary-csv --csv; do
    timeout 30 "$peer" "${common[@]}" "$flag" "$gone/out" > "$d/output" 2>&1
    status=$?
    written=no
    [ -s "$gone/out" ] && written=yes
    said=$(sed "s|$d|TMP|g" "$d/output")
    echo "$flag into a directory that does not exist: exit status $status, file written: $written, output: ${said:-none}"
done
