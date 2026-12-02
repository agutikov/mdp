#!/usr/bin/env bash
# Runs two mdp_peer processes on loopback and prints their summaries.
# Receiver arguments, then "--", then sender arguments:
#   tools/report_pair.sh --expect-sources 1 -- --count 20000 --size 1KiB
# Environment: PEER (default build/src/peer/mdp_peer), RP / SP (receiver and
# sender ports, default 19000 / 19001), RCPU / SCPU (CPU lists the receiver /
# sender process is pinned to with taskset, default unpinned). The command
# lines are echoed.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
peer=${PEER:-$root/build/src/peer/mdp_peer}
rp=${RP:-19000}; sp=${SP:-19001}
rpre=(); spre=()
[ -n "${RCPU:-}" ] && rpre=(taskset -c "$RCPU")
[ -n "${SCPU:-}" ] && spre=(taskset -c "$SCPU")
recv=(); send=(); cur=recv
for a in "$@"; do
    if [ "$a" = "--" ]; then cur=send; else eval "$cur+=(\"\$a\")"; fi
done
out=$(mktemp -d /tmp/report-pair.XXXXXX)
trap 'rm -rf "$out"' EXIT
echo "+ mdp_peer --listen 127.0.0.1:$rp --log-level warn ${recv[*]}"
echo "+ mdp_peer --listen 127.0.0.1:$sp --dest 127.0.0.1:$rp --log-level warn ${send[*]}"
"${rpre[@]}" "$peer" --listen 127.0.0.1:"$rp" --log-level warn "${recv[@]}" >"$out/r" 2>&1 &
rpid=$!
sleep 0.3
"${spre[@]}" "$peer" --listen 127.0.0.1:"$sp" --dest 127.0.0.1:"$rp" --log-level warn "${send[@]}" >"$out/s" 2>&1
echo "sender exit status $?"
wait $rpid
echo "receiver exit status $?"
echo "--- sender"; sed -n '/^summary/,$p' "$out/s"
echo "--- receiver"; sed -n '/^summary/,$p' "$out/r"
