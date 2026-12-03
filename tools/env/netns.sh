#!/usr/bin/env bash
# Two network namespaces joined by a veth pair (optionally through a bridge namespace), for runs that
# need a real link between the peers: an MTU other than the loopback's, netem, offloads. Written for
# the owner (root); the agent only ever runs it with --dry-run, and `show` / `check` need root only
# to enter a namespace.
#
# Usage: netns.sh [--dry-run] [--mtu N] [--bridge] [--allow-unavailable] up | down | show | check
#   up      namespace mdp-a (10.78.0.1/24, device mdp-a0) and mdp-b (10.78.0.2/24, mdp-b0), both ends at
#           the MTU (default 1500; 576, 1500, 9000 and 65535 are the sweep's; the veth driver takes at
#           most 65535, the loopback's 65536 is only on lo), IPv6 off. --bridge puts a third namespace
#           mdp-sw with a bridge between them (a-mdp-sa-bridge-mdp-sb-b). Idempotent: a namespace that
#           exists is kept, address, MTU and link state are set again; a half-made state is refused
#           (run down first).
#   down    deletes the namespaces (the veth pairs go with them)
#   show    addresses, links, queueing disciplines and counters of every existing namespace
#   check   exits 1 when a namespace, an address, the MTU or the link state differs from what `up`
#           with the same options makes; reads with `ip netns exec`, so it needs root
#
# Impair the link with netem.sh, change offloads with offload.sh. The commands are printed with a
# leading "+" as they run.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--mtu N] [--bridge] [--allow-unavailable] up | down | show | check"
mtu=1500
bridge=0
cmd=
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) env_dry=1 ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        --bridge) bridge=1 ;;
        --mtu) [ $# -ge 2 ] || die_usage "$usage"; mtu=$2; shift ;;
        up | down | show | check) cmd=$1 ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"
is_uint "$mtu" && [ "$mtu" -ge 68 ] && [ "$mtu" -le 65535 ] || die_usage "--mtu: $mtu is outside 68..65535 (the veth driver's range)"

# One endpoint: its namespace, device and address; the bridge ports belong to mdp-sw.
endpoints() {
    echo "$env_ns_a $env_dev_a $env_ip_a"
    echo "$env_ns_b $env_dev_b $env_ip_b"
}

all_ns() {
    echo "$env_ns_a"
    echo "$env_ns_b"
    echo "$env_ns_sw"
}

up() {
    local present=0 ns
    for ns in "$env_ns_a" "$env_ns_b"; do ns_exists "$ns" && present=$((present + 1)); done
    if [ "$present" -eq 1 ]; then
        die_usage "only one of $env_ns_a, $env_ns_b exists: a half-made state; run '$env_self down' first"
    fi
    if [ "$present" -eq 0 ]; then
        x ip netns add "$env_ns_a"
        x ip netns add "$env_ns_b"
        if [ "$bridge" -eq 0 ]; then
            x ip link add "$env_dev_a" type veth peer name "$env_dev_b"
            x ip link set "$env_dev_a" netns "$env_ns_a"
            x ip link set "$env_dev_b" netns "$env_ns_b"
        else
            x ip netns add "$env_ns_sw"
            x ip link add "$env_dev_a" type veth peer name "$env_port_a"
            x ip link add "$env_dev_b" type veth peer name "$env_port_b"
            x ip link set "$env_dev_a" netns "$env_ns_a"
            x ip link set "$env_dev_b" netns "$env_ns_b"
            x ip link set "$env_port_a" netns "$env_ns_sw"
            x ip link set "$env_port_b" netns "$env_ns_sw"
            x ip -n "$env_ns_sw" link add "$env_bridge" type bridge
            x ip -n "$env_ns_sw" link set "$env_port_a" master "$env_bridge"
            x ip -n "$env_ns_sw" link set "$env_port_b" master "$env_bridge"
        fi
    else
        note "$env_ns_a and $env_ns_b exist: kept, addresses, MTU and link state set again"
    fi
    x ip -n "$env_ns_a" addr replace "$env_ip_a/24" dev "$env_dev_a"
    x ip -n "$env_ns_b" addr replace "$env_ip_b/24" dev "$env_dev_b"
    x ip -n "$env_ns_a" link set dev "$env_dev_a" mtu "$mtu" up
    x ip -n "$env_ns_b" link set dev "$env_dev_b" mtu "$mtu" up
    if [ "$bridge" -eq 1 ]; then
        x ip -n "$env_ns_sw" link set dev "$env_port_a" mtu "$mtu" up
        x ip -n "$env_ns_sw" link set dev "$env_port_b" mtu "$mtu" up
        x ip -n "$env_ns_sw" link set dev "$env_bridge" mtu "$mtu" up
    fi
    for ns in "$env_ns_a" "$env_ns_b"; do
        x ip -n "$ns" link set dev lo up
        x ip netns exec "$ns" sysctl -qw net.ipv6.conf.all.disable_ipv6=1
    done
    note "next: $env_self check --mtu $mtu$([ "$bridge" -eq 1 ] && echo ' --bridge')"
}

down() {
    local ns
    for ns in $(all_ns); do
        if ns_exists "$ns"; then x ip netns del "$ns"; else note "$ns: absent"; fi
    done
}

show() {
    local ns out
    for ns in $(all_ns); do
        if ! ns_exists "$ns"; then
            echo "$ns: absent"
            continue
        fi
        echo "== $ns =="
        if ! out=$(in_ns "$ns" ip -br addr 2>&1); then
            echo "unavailable (${out%%$'\n'*}): $ns"
            continue
        fi
        echo "$out"
        in_ns "$ns" ip -s link show type veth || true
        in_ns "$ns" tc -s qdisc show || true
    done
}

# link_info NS DEV: sets link_mtu and link_up from `ip -o link`; returns 1 and sets link_err when unreadable.
link_info() {
    local out
    link_err=
    if ! out=$(in_ns "$1" ip -o link show dev "$2" 2>&1); then
        link_err=${out%%$'\n'*}
        return 1
    fi
    link_mtu=$(awk '{ for (i = 1; i < NF; i++) if ($i == "mtu") { print $(i + 1); exit } }' <<<"$out")
    if grep -Eq '<[^>]*[<,]?UP[,>]' <<<"$out" && grep -q 'LOWER_UP' <<<"$out"; then link_up=yes; else link_up=no; fi
}

# check_end NS DEV ADDRESS: the device exists, has the address, the MTU and the link is up.
check_end() {
    local ns=$1 dev=$2 addr=$3 out
    if ! ns_exists "$ns"; then
        fail "namespace $ns is absent"
        return
    fi
    if ! link_info "$ns" "$dev"; then
        case "$link_err" in
            *"Cannot find device"* | *"does not exist"*) fail "$ns: device $dev is absent" ;;
            *) unavail "$ns/$dev" "$link_err" ;;
        esac
        return
    fi
    expect "$ns/$dev: MTU" "$link_mtu" "$mtu"
    expect "$ns/$dev: link up" "$link_up" yes
    out=$(in_ns "$ns" ip -o -4 addr show dev "$dev" 2>&1 || true)
    if grep -q "inet $addr/24" <<<"$out"; then ok "$ns/$dev: address $addr/24"; else fail "$ns/$dev: address $addr/24 missing ($(tr -s ' ' <<<"${out:-none}" | head -c 120))"; fi
}

check() {
    local ns dev addr out
    while read -r ns dev addr; do check_end "$ns" "$dev" "$addr"; done < <(endpoints)
    if [ "$bridge" -eq 1 ]; then
        if ! ns_exists "$env_ns_sw"; then
            fail "namespace $env_ns_sw is absent"
        elif out=$(in_ns "$env_ns_sw" ip -o link show master "$env_bridge" 2>&1); then
            for dev in "$env_port_a" "$env_port_b"; do
                if grep -q " $dev[@:]" <<<"$out"; then ok "$env_ns_sw: $dev is a port of $env_bridge"; else fail "$env_ns_sw: $dev is not a port of $env_bridge"; fi
            done
        else
            unavail "$env_ns_sw/$env_bridge" "${out%%$'\n'*}"
        fi
    elif ns_exists "$env_ns_sw"; then
        fail "namespace $env_ns_sw exists but --bridge was not given"
    fi
    finish
}

case "$cmd" in
    up) need_root up; up ;;
    down) need_root down; down ;;
    show) show ;;
    check) check ;;
esac
