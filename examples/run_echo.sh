#!/usr/bin/env bash
# Runs the echo pair once on loopback: run_echo.sh <echo_server> <echo_client>
set -euo pipefail
server=$1
client=$2
count=50
out=$(mktemp)
trap 'kill "$pid" 2>/dev/null || true; rm -f "$out"' EXIT
"$server" 127.0.0.1 0 "$count" >"$out" &
pid=$!
for _ in $(seq 100); do
    grep -q 'echo server on' "$out" && break
    sleep 0.05
done
port=$(sed -n 's/^echo server on .*:\([0-9]*\)$/\1/p' "$out")
[ -n "$port" ] || { echo "run_echo: the server did not start" >&2; exit 1; }
"$client" 127.0.0.1 "$port" "$count"
wait "$pid"
