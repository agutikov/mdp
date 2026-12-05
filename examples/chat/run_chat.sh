#!/usr/bin/env bash
# Runs a chat on loopback with clients in --plain mode: run_chat.sh <server> <client>. Each step waits for the line it
# expects, so nothing here depends on how fast the machine is.
set -euo pipefail
server=$1
client=$2
dir=$(mktemp -d "${TMPDIR:-/tmp}/chat.XXXXXX")
trap 'for p in $(jobs -p); do kill -9 "$p" 2>/dev/null || true; done; rm -rf "$dir"' EXIT

fail() {
    echo "run_chat: $1" >&2
    tail -n +1 "$dir"/*.out >&2
    exit 1
}
expect() {  # FILE LINE [COUNT]: waits until FILE holds LINE exactly, COUNT times (default 1)
    for _ in $(seq 600); do
        [ "$(grep -cxF -- "$2" "$dir/$1.out" || true)" -ge "${3:-1}" ] && return 0
        sleep 0.05
    done
    fail "$1: no line '$2' (${3:-1} times)"
}
start_server() {  # PORT
    "$server" 127.0.0.1 "$1" >"$dir/server.out" &
    server_pid=$!
    for _ in $(seq 200); do
        grep -q 'chat server on' "$dir/server.out" && break
        sleep 0.05
    done
    port=$(sed -n 's/^chat server on .*:\([0-9]*\)$/\1/p' "$dir/server.out")
    [ -n "$port" ] || fail "the server did not start"
}
join() {  # NAME FD: a client that reads what is written to descriptor FD
    mkfifo "$dir/$1.in"
    "$client" 127.0.0.1 "$port" "$1" --plain <"$dir/$1.in" >"$dir/$1.out" &
    eval "${1}_pid=$!"
    eval "exec $2>\"$dir/$1.in\""
}

start_server 0
join alice 3
expect alice '* here: alice'
join bob 4
expect bob '* here: alice, bob'
expect alice '* bob joined'
echo 'hi all' >&3
expect alice 'alice: hi all'
expect bob 'alice: hi all'
echo '/msg alice psst' >&4
expect alice '[bob → you] psst'
expect bob '[you → alice] psst'
echo '/msg dave yo' >&4
expect bob '* error: no such user: dave'
printf 'a\033[2Jb\n' >&4
expect alice 'bob: a?[2Jb'

# a taken name and a bad one are refused
for name in alice 'no spaces'; do
    if "$client" 127.0.0.1 "$port" "$name" --plain </dev/null >"$dir/refused.out"; then
        fail "'$name' was let in"
    fi
    grep -q '^\* refused: ' "$dir/refused.out" || fail "'$name': no refusal"
done

# lines given before the server answered are said after it did; the end of the input leaves
printf 'quick one\n/who\n' | "$client" 127.0.0.1 "$port" carol --plain >"$dir/carol.out" || fail "carol failed"
expect alice 'carol: quick one'
expect alice '* carol left'

# a client that dies is noticed by its silence
kill -9 "$bob_pid"
wait "$bob_pid" 2>/dev/null || true
expect alice '* bob left'
echo '/who' >&3
expect alice '* here: alice'  2

# a server that dies and comes back: the client joins again
kill -9 "$server_pid"
wait "$server_pid" 2>/dev/null || true
expect alice '* the server is not answering'
start_server "$port"
expect alice '* here: alice' 3
echo '/quit' >&3
wait "$alice_pid" || fail "alice failed"
expect server 'alice left'
kill "$server_pid"
wait "$server_pid" || fail "the server failed"
echo "run_chat: ok"
