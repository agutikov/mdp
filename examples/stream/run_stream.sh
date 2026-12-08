#!/usr/bin/env bash
# Runs the stream pair once on loopback: run_stream.sh <stream_sink> <stream_source>
set -euo pipefail
sink=$1
source=$2
count=20000
out=$(mktemp)
trap 'kill "$pid" 2>/dev/null || true; rm -f "$out"' EXIT
"$sink" 127.0.0.1 0 "$count" >"$out" &
pid=$!
for _ in $(seq 100); do
    grep -q 'stream sink on' "$out" && break
    sleep 0.05
done
port=$(sed -n 's/^stream sink on .*:\([0-9]*\)$/\1/p' "$out")
[ -n "$port" ] || { echo "run_stream: the sink did not start" >&2; exit 1; }
"$source" 127.0.0.1 "$port" "$count"
wait "$pid"
cat "$out"
