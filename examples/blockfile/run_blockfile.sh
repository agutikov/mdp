#!/usr/bin/env bash
# Runs the blockfile pair on loopback with a small file under $TMPDIR (default /tmp): run_blockfile.sh <server> <client>.
# Writes every block, reads them back checked, mixes both, asks past the end of the file, and shows that the file
# belongs to one client until that client falls silent. Nothing here depends on how fast the machine is.
set -euo pipefail
server=$1
client=$2
dir=$(mktemp -d "${TMPDIR:-/tmp}/blockfile.XXXXXX")
pid=
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || true; rm -rf "$dir"' EXIT

fail() {
    echo "run_blockfile: $1" >&2
    cat "$dir"/*.out >&2
    exit 1
}
start() {  # RELEASE_AFTER
    "$server" 127.0.0.1 0 "$dir/data" --size 256K --release-after "$1" >"$dir/server.out" &
    pid=$!
    for _ in $(seq 200); do
        grep -q 'blockfile server on' "$dir/server.out" && break
        sleep 0.05
    done
    port=$(sed -n 's/^blockfile server on .*:\([0-9]*\): 64 blocks$/\1/p' "$dir/server.out")
    [ -n "$port" ] || fail "the server did not start"
}
stop() {
    kill "$pid"
    wait "$pid" || fail "the server failed"
    pid=
}
run() {  # OUTPUT CLIENT_ARGUMENTS...
    local out=$dir/$1.out
    shift
    "$client" 127.0.0.1 "$port" "$@" >"$out" 2>&1
}
expect() {  # OUTPUT PATTERN
    grep -qE "$2" "$dir/$1.out" || fail "$1: no line matches '$2'"
}

start 600
# 2000 writes to 64 blocks write every block (the choice of blocks is seeded)
run write --connections 2 --depth 32 --ops 1000 --read-percent 0 || fail "writing failed"
expect write '^write +2000 ops'
expect write '^failed: 0 timeouts, 0 error replies$'
run read --connections 2 --depth 32 --ops 500 --read-percent 100 --check || fail "reading failed"
expect read '^checked: 1000 blocks read, 0 never written, 0 wrong$'
run mixed --connections 4 --depth 16 --ops 500 --read-percent 70 --check || fail "the mixed load failed"
expect mixed ' 0 never written, 0 wrong$'
if run beyond --connections 1 --ops 200 --span 128; then
    fail "requests past the end of the file succeeded"
fi
expect beyond '^failed: 0 timeouts, [1-9][0-9]* error replies$'
# the owner is still the first address: another one is refused
if run other --local 127.0.0.2 --connections 1 --ops 1; then
    fail "a second client was served"
fi
expect other 'the file belongs to another client'
stop
expect server '^served [1-9][0-9]* reads, [1-9][0-9]* writes in [1-9][0-9]* confirmations; refused [1-9][0-9]*; malformed 0; not sent 0$'

# once the owner has been silent long enough, the next client gets the file
start 1
run first --connections 1 --ops 10 || fail "the first client failed"
served=
for _ in $(seq 100); do
    if run second --local 127.0.0.2 --connections 1 --ops 10; then
        served=yes
        break
    fi
    sleep 0.2
done
[ -n "$served" ] || fail "the file was not released"
expect server '^released by 127\.0\.0\.1$'
stop
echo "run_blockfile: ok"
