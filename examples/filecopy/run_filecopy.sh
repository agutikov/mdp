#!/usr/bin/env bash
# Copies a file of 50 MiB and a bit over loopback with the filecopy pair, on a tmpfs (no drive is read or written):
# run_filecopy.sh <file_sink> <file_source>
set -euo pipefail
sink=$1
source=$2
dir=$(mktemp -d "${TMPDIR:-/tmp}/filecopy.XXXXXX")
[ "$(stat -f -c %T "$dir")" = tmpfs ] || { echo "run_filecopy: $dir is not on a tmpfs: no drive is read or written" >&2; exit 1; }
log=$dir/sink.log
trap 'kill "$pid" 2>/dev/null || true; rm -rf "$dir"' EXIT
head -c 52428837 /dev/urandom >"$dir/in"
bytes=$(stat -c %s "$dir/in")
"$sink" 127.0.0.1 0 "$dir/out" "$bytes" >"$log" &
pid=$!
for _ in $(seq 100); do
    grep -q 'file sink on' "$log" && break
    sleep 0.05
done
port=$(sed -n 's/^file sink on .*:\([0-9]*\)$/\1/p' "$log")
[ -n "$port" ] || { echo "run_filecopy: the sink did not start" >&2; exit 1; }
"$source" 127.0.0.1 "$port" "$dir/in"
wait "$pid"
cat "$log"
cmp "$dir/in" "$dir/out"
echo "the copy is the file"
