#!/usr/bin/env bash
# Two network namespaces joined by a veth pair at MTU 1500, for the owner to check the MTU
# guard of the library on a real path (needs root: `sudo tools/env/mtu_netns.sh run`).
# Nothing here is run by the agent: --dry-run prints every command and executes none.
#
# Usage: mtu_netns.sh [--dry-run] [--mtu N] [--peer PATH] up | down | show | run
#   up     create the namespaces mdp-mtu-snd (10.77.0.1/24, veth mdpv-snd) and mdp-mtu-rcv
#          (10.77.0.2/24, veth mdpv-rcv), both ends at the MTU (default 1500), IPv6 off so
#          that the link carries nothing but what the library sends
#   down   delete both namespaces (the veth pair goes with them)
#   show   addresses, MTUs and the kernel counters of both ends (UDP, IP fragmentation, the veth)
#   run    up, then the three experiments below, then down; exit status 0 when every expectation
#          holds, 1 when one does not (each is printed as "ok:" or "FAIL:")
#
# Expected outcome (MTU 1500, mdp_peer from build/src/peer/mdp_peer, or --peer PATH):
#
#   A. block_size 4 KiB, sender bound to every address, destination 10.77.0.2.
#      The largest datagram is 20 + 4096 + 28 = 4144 bytes, above the MTU of 1500. The sender
#      exits 2 at connect() with a message that names both numbers ("... is 4144 bytes
#      (block_size 4096) but the MTU of the path is 1500 ..."). No datagram of the library is
#      on the wire: in the sender's namespace Udp OutDatagrams, Ip OutRequests and Ip FragCreates
#      do not move; in the receiver's namespace Udp InDatagrams does not move either.
#
#   B. block_size 4 KiB, sender bound to the veth address 10.77.0.1. The context itself cannot
#      work on that interface: the constructor throws, the sender exits 2 naming the MTU 1500 and
#      the datagram 4144, and nothing is on the wire (the same counters).
#
#   C. block_size 1 KiB on both ends: the largest datagram is 20 + 1024 + 28 = 1072 bytes, it fits.
#      A sender of 1000 messages of 4000 bytes (four blocks each) and a receiver both exit 0, every
#      message arrives intact (the peers' verdicts), and Ip FragCreates / FragOKs in both
#      namespaces do not move: nothing was fragmented.
#
# The commands are printed with a leading "+" as they are run, so the log is the record.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
dry=0
mtu=1500
peer="$root/build/src/peer/mdp_peer"
snd=mdp-mtu-snd
rcv=mdp-mtu-rcv
snd_if=mdpv-snd
rcv_if=mdpv-rcv
snd_ip=10.77.0.1
rcv_ip=10.77.0.2
port=9000

while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) dry=1 ;;
        --mtu) mtu=$2; shift ;;
        --peer) peer=$2; shift ;;
        up | down | show | run) cmd=$1 ;;
        *) echo "usage: $0 [--dry-run] [--mtu N] [--peer PATH] up | down | show | run" >&2; exit 2 ;;
    esac
    shift
done
cmd=${cmd:-}
[ -n "$cmd" ] || { echo "usage: $0 [--dry-run] [--mtu N] [--peer PATH] up | down | show | run" >&2; exit 2; }

# Prints a command and, unless --dry-run, runs it.
x() {
    echo "+ $*"
    if [ "$dry" -eq 0 ]; then "$@"; fi
}

need_root() {
    if [ "$dry" -eq 0 ] && [ "$(id -u)" -ne 0 ]; then
        echo "$0: $cmd needs root (run it with sudo), or use --dry-run to print the commands" >&2
        exit 2
    fi
}

up() {
    x ip netns add "$snd"
    x ip netns add "$rcv"
    x ip link add "$snd_if" type veth peer name "$rcv_if"
    x ip link set "$snd_if" netns "$snd"
    x ip link set "$rcv_if" netns "$rcv"
    x ip -n "$snd" addr add "$snd_ip/24" dev "$snd_if"
    x ip -n "$rcv" addr add "$rcv_ip/24" dev "$rcv_if"
    x ip -n "$snd" link set dev "$snd_if" mtu "$mtu" up
    x ip -n "$rcv" link set dev "$rcv_if" mtu "$mtu" up
    x ip -n "$snd" link set dev lo up
    x ip -n "$rcv" link set dev lo up
    x ip netns exec "$snd" sysctl -qw net.ipv6.conf.all.disable_ipv6=1
    x ip netns exec "$rcv" sysctl -qw net.ipv6.conf.all.disable_ipv6=1
}

down() {
    x ip netns del "$snd"
    x ip netns del "$rcv"
}

# One counter of /proc/net/snmp in a namespace: counter NS Proto Field.
counter() {
    ip netns exec "$1" awk -v proto="$2:" -v field="$3" '
        $1 == proto && !seen { for (i = 2; i <= NF; i++) col[$i] = i; seen = 1; next }
        $1 == proto { print $(col[field]); exit }' /proc/net/snmp
}

show() {
    for ns in "$snd" "$rcv"; do
        x ip -n "$ns" -br addr
        x ip -n "$ns" -s link show type veth
        if [ "$dry" -eq 0 ]; then
            for c in "Udp OutDatagrams" "Udp InDatagrams" "Ip OutRequests" "Ip FragCreates" "Ip FragOKs" "Ip ReasmReqds"; do
                # shellcheck disable=SC2086
                echo "$ns: $c = $(counter "$ns" $c)"
            done
        else
            echo "+ (reads Udp OutDatagrams, Udp InDatagrams, Ip OutRequests, Ip FragCreates, Ip FragOKs, Ip ReasmReqds of $ns from /proc/net/snmp)"
        fi
    done
}

failures=0
expect() { # expect "what" actual wanted
    if [ "$2" = "$3" ]; then echo "ok: $1 ($2)"; else echo "FAIL: $1: $2, expected $3"; failures=$((failures + 1)); fi
}

has() { # has FILE REGEX: yes when a line matches
    if grep -q -- "$2" "$1"; then echo yes; else echo no; fi
}

wire_counters() { # prints the counters that say whether a datagram left the sender or reached the receiver
    echo "$(counter "$snd" Udp OutDatagrams) $(counter "$snd" Ip OutRequests) $(counter "$snd" Ip FragCreates) $(counter "$rcv" Udp InDatagrams)"
}

experiments() {
    local tmp
    tmp=$(mktemp -d)
    if [ "$dry" -eq 1 ]; then
        echo "+ (experiment A) receiver in $rcv: timeout 20 $peer --listen :$port --block-size 4KiB --expect-sources 1 --quiet"
        echo "+ (experiment A) sender in $snd: $peer --dest $rcv_ip:$port --block-size 4KiB --count 10 --quiet   # expected exit 2, no datagram"
        echo "+ (experiment B) sender in $snd: $peer --listen $snd_ip:0 --dest $rcv_ip:$port --block-size 4KiB --count 10 --quiet   # expected exit 2, no datagram"
        echo "+ (experiment C) receiver in $rcv and sender in $snd, --block-size 1KiB, 1000 messages of 4000 bytes   # expected exit 0, no fragments"
        rmdir "$tmp"
        return
    fi

    # A: connect() refuses the route.
    local before after rc=0
    before=$(wire_counters)
    echo "+ ip netns exec $rcv timeout 20 $peer --listen :$port --block-size 4KiB --expect-sources 1 --quiet &"
    ip netns exec "$rcv" timeout 20 "$peer" --listen ":$port" --block-size 4KiB --expect-sources 1 --quiet >"$tmp/a-rcv.log" 2>&1 &
    local rcv_pid=$!
    sleep 1
    echo "+ ip netns exec $snd $peer --dest $rcv_ip:$port --block-size 4KiB --count 10 --quiet"
    ip netns exec "$snd" "$peer" --dest "$rcv_ip:$port" --block-size 4KiB --count 10 --quiet >"$tmp/a-snd.log" 2>&1 || rc=$?
    sleep 1
    after=$(wire_counters)
    kill "$rcv_pid" 2>/dev/null || true
    wait "$rcv_pid" 2>/dev/null || true
    expect "A: the sender exits at connect()" "$rc" 2
    expect "A: the message names the datagram size" "$(has "$tmp/a-snd.log" '4144 bytes')" yes
    expect "A: the message names the MTU" "$(has "$tmp/a-snd.log" 'MTU of the path is 1500')" yes
    expect "A: no datagram on the wire (Udp OutDatagrams, Ip OutRequests, Ip FragCreates, receiver Udp InDatagrams)" "$after" "$before"
    cat "$tmp/a-snd.log"

    # B: the bound interface is too small, the context is not created.
    rc=0
    before=$(wire_counters)
    echo "+ ip netns exec $snd $peer --listen $snd_ip:0 --dest $rcv_ip:$port --block-size 4KiB --count 10 --quiet"
    ip netns exec "$snd" "$peer" --listen "$snd_ip:0" --dest "$rcv_ip:$port" --block-size 4KiB --count 10 --quiet >"$tmp/b-snd.log" 2>&1 || rc=$?
    after=$(wire_counters)
    expect "B: the sender exits at construction" "$rc" 2
    expect "B: the message names the MTU and the datagram size" "$(has "$tmp/b-snd.log" '4144 bytes.*MTU.*1500')" yes
    expect "B: no datagram on the wire" "$after" "$before"
    cat "$tmp/b-snd.log"

    # C: 1 KiB blocks fit; nothing is fragmented.
    local frag_before frag_after
    frag_before="$(counter "$snd" Ip FragCreates) $(counter "$snd" Ip FragOKs) $(counter "$rcv" Ip FragCreates) $(counter "$rcv" Ip ReasmReqds)"
    echo "+ ip netns exec $rcv $peer --listen :$port --block-size 1KiB --expect-sources 1 --quiet --json $tmp/c-rcv.json &"
    ip netns exec "$rcv" "$peer" --listen ":$port" --block-size 1KiB --expect-sources 1 --quiet --json "$tmp/c-rcv.json" >"$tmp/c-rcv.log" 2>&1 &
    rcv_pid=$!
    sleep 1
    rc=0
    echo "+ ip netns exec $snd $peer --dest $rcv_ip:$port --block-size 1KiB --size 4000 --count 1000 --quiet --json $tmp/c-snd.json"
    ip netns exec "$snd" "$peer" --dest "$rcv_ip:$port" --block-size 1KiB --size 4000 --count 1000 --quiet --json "$tmp/c-snd.json" >"$tmp/c-snd.log" 2>&1 || rc=$?
    expect "C: the sender exits 0" "$rc" 0
    rc=0
    wait "$rcv_pid" || rc=$?
    expect "C: the receiver exits 0 (every message arrived intact)" "$rc" 0
    frag_after="$(counter "$snd" Ip FragCreates) $(counter "$snd" Ip FragOKs) $(counter "$rcv" Ip FragCreates) $(counter "$rcv" Ip ReasmReqds)"
    expect "C: nothing was fragmented or reassembled" "$frag_after" "$frag_before"
    cat "$tmp/c-snd.log" "$tmp/c-rcv.log"
    echo "logs and summaries: $tmp"
}

need_root
case "$cmd" in
    up) up ;;
    down) down ;;
    show) show ;;
    run)
        up
        trap 'down' EXIT
        show
        experiments
        show
        if [ "$dry" -eq 0 ]; then
            if [ "$failures" -eq 0 ]; then echo "every expectation holds"; else echo "$failures expectation(s) failed"; exit 1; fi
        fi
        ;;
esac
