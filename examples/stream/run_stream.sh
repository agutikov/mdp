#!/usr/bin/env bash
# Runs the stream pair on loopback: run_stream.sh <stream_sink> <stream_source>. Once with every word of every message checked, and
# once with a source that does not write them, which the sink must find out.
set -euo pipefail
sink=$1
source=$2
count=20000
out=$(mktemp)
trap 'kill "$pid" 2>/dev/null || true; rm -f "$out"' EXIT

start() {  # SINK_ARGUMENTS...
    "$sink" 127.0.0.1 0 "$count" "$@" >"$out" &
    pid=$!
    for _ in $(seq 100); do
        grep -q 'stream sink on' "$out" && break
        sleep 0.05
    done
    port=$(sed -n 's/^stream sink on .*:\([0-9]*\)$/\1/p' "$out")
    [ -n "$port" ] || { echo "run_stream: the sink did not start" >&2; exit 1; }
}

start --check
"$source" 127.0.0.1 "$port" "$count" --check
wait "$pid"
cat "$out"
grep -qx "received $count of $count messages, 0 wrong or repeated" "$out" || { echo "run_stream: the sink did not receive it all" >&2; exit 1; }

# a source that writes no words: every message is wrong to a sink that checks, and the sink says so
start --check --idle 2
"$source" 127.0.0.1 "$port" "$count" || true
if wait "$pid"; then
    echo "run_stream: the sink did not notice the messages without their words" >&2
    exit 1
fi
grep -q "received 0 of $count messages, $count wrong or repeated" "$out" || { cat "$out" >&2; echo "run_stream: not every message was found wrong" >&2; exit 1; }
echo "run_stream: ok"
