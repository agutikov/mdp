#!/usr/bin/env bash
# The report's contrast run: the original build, 1:1 on loopback, directly and
# through tools/udp_shim.py dropping 10 % of sender-to-receiver datagrams.
# What it shows: the original prints rates; it has no verification, no
# retransmission and no delivery to an application.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
orig=$("$root/tools/build_original.sh" 2>/dev/null)
out=$(mktemp -d /tmp/report-orig.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$out"' EXIT
last() { grep '^send:' "$1" | tail -2 | head -1; }
echo "== no loss"
echo "+ mdp_peer 127.0.0.1 19100                     (receiver Y)"
echo "+ mdp_peer 127.0.0.1 19101 127.0.0.1 19100     (sender X), 4 s"
timeout 4.5 stdbuf -oL "$orig" 127.0.0.1 19100 >"$out/y" 2>&1 &
sleep 0.5
timeout 4 stdbuf -oL "$orig" 127.0.0.1 19101 127.0.0.1 19100 >"$out/x" 2>&1
sleep 0.5
echo "X: $(last "$out/x")"
echo "Y: $(last "$out/y")"
echo "== 10 % drop X -> Y in tools/udp_shim.py"
echo "+ tools/udp_shim.py --listen 127.0.0.1:19111 --target 127.0.0.1:19110 --drop-fwd 0.1 --seed 7 --duration 4.5 --summary shim.json"
timeout 4.5 stdbuf -oL "$orig" 127.0.0.1 19110 >"$out/y" 2>&1 &
python3 "$root/tools/udp_shim.py" --listen 127.0.0.1:19111 --target 127.0.0.1:19110 --drop-fwd 0.1 --seed 7 --duration 4.5 --summary "$out/shim.json" >/dev/null 2>&1 &
sleep 0.5
timeout 4 stdbuf -oL "$orig" 127.0.0.1 19112 127.0.0.1 19111 >"$out/x" 2>&1
sleep 1.5
echo "X: $(last "$out/x")"
echo "Y: $(last "$out/y")"
echo "shim: $(cat "$out/shim.json")"
