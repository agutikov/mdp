#!/usr/bin/env bash
# Socket buffer limits and busy polling (net.core.rmem_max, wmem_max, udp_mem, ...) for the runs that ask
# the library for large socket buffers. Written for the owner (root); the agent only runs it with
# --dry-run. `show` and `check` read with `sysctl -n` and need no root.
#
# Usage: sysctl.sh [--dry-run] [--ns NS] [values] [--allow-unavailable] up | down | show | check
#   up      prints each key's current value and the command that restores it, records the first value
#           seen in $MDP_ENV_STATE (default /run/mdp-env), then sysctl -w
#   down    sysctl -w with the recorded values, then forgets them
#   show    the current value of every key this script knows
#   check   compares the keys given with the current values (exit 1 on a difference)
#
# Values (each one key; --buffers sets both rmem_max and wmem_max):
#   --buffers BYTES  --rmem-max BYTES  --wmem-max BYTES  --rmem-default BYTES  --wmem-default BYTES
#   --udp-mem "MIN PRESSURE MAX" (pages)  --udp-rmem-min BYTES  --udp-wmem-min BYTES
#   --busy-poll US  --busy-read US  --netdev-max-backlog N  --set KEY=VALUE (any key)
# --ns NS reads and writes in that namespace (net.core.rmem_max and wmem_max are global on some
# kernels: the value read back there is the one that counts).
#
# The library reads back what the kernel accepted for a socket buffer and warns when it is capped by
# rmem_max / wmem_max: a request above these limits is silently halved or capped otherwise.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--ns NS] [--buffers B | --rmem-max B | --wmem-max B | --rmem-default B | --wmem-default B | --udp-mem 'MIN PRES MAX' | --udp-rmem-min B | --udp-wmem-min B | --busy-poll US | --busy-read US | --netdev-max-backlog N | --set KEY=VALUE]... [--allow-unavailable] up | down | show | check"
ns=-
cmd=
keys=()
vals=()

add() { keys+=("$1"); vals+=("$2"); }

# The keys show reports.
known="net.core.rmem_max net.core.rmem_default net.core.wmem_max net.core.wmem_default net.ipv4.udp_mem net.ipv4.udp_rmem_min net.ipv4.udp_wmem_min net.core.busy_poll net.core.busy_read net.core.netdev_max_backlog"

while [ $# -gt 0 ]; do
    opt=$1
    case "$opt" in
        --dry-run) env_dry=1 ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        up | down | show | check) cmd=$opt ;;
        --ns | --buffers | --rmem-max | --wmem-max | --rmem-default | --wmem-default | --udp-mem | --udp-rmem-min | --udp-wmem-min | --busy-poll | --busy-read | --netdev-max-backlog | --set)
            [ $# -ge 2 ] || die_usage "$opt needs a value"
            val=$2
            shift
            case "$opt" in
                --ns) ns=$val ;;
                --set)
                    [[ "$val" =~ ^[a-z0-9_]+(\.[a-z0-9_]+)+=.+$ ]] || die_usage "--set: KEY=VALUE with a dotted key, not '$val'"
                    add "${val%%=*}" "${val#*=}"
                    ;;
                --udp-mem)
                    [[ "$val" =~ ^[0-9]+[[:space:]]+[0-9]+[[:space:]]+[0-9]+$ ]] || die_usage "--udp-mem: 'MIN PRESSURE MAX' in pages, not '$val'"
                    add net.ipv4.udp_mem "$(squash "$val")"
                    ;;
                *)
                    is_uint "$val" || die_usage "$opt: '$val' is not a whole number"
                    case "$opt" in
                        --buffers) add net.core.rmem_max "$val"; add net.core.wmem_max "$val" ;;
                        --rmem-max) add net.core.rmem_max "$val" ;;
                        --wmem-max) add net.core.wmem_max "$val" ;;
                        --rmem-default) add net.core.rmem_default "$val" ;;
                        --wmem-default) add net.core.wmem_default "$val" ;;
                        --udp-rmem-min) add net.ipv4.udp_rmem_min "$val" ;;
                        --udp-wmem-min) add net.ipv4.udp_wmem_min "$val" ;;
                        --busy-poll) add net.core.busy_poll "$val" ;;
                        --busy-read) add net.core.busy_read "$val" ;;
                        --netdev-max-backlog) add net.core.netdev_max_backlog "$val" ;;
                    esac
                    ;;
            esac
            ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"
if [ "${#keys[@]}" -eq 0 ] && { [ "$cmd" = up ] || [ "$cmd" = check ]; }; then die_usage "$cmd: no value given (--buffers BYTES, --rmem-max BYTES, ...)"; fi

state_name() { echo "sysctl-$(if [ "$ns" = - ]; then echo host; else echo "$ns"; fi)"; }

# The value of a key as one line with single spaces; when it is unreadable returns 1 and prints the reason.
current() {
    local out
    if ! out=$(in_ns "$ns" sysctl -n "$1" 2>&1); then
        echo "${out%%$'\n'*}"
        return 1
    fi
    squash "$out"
}

up() {
    local i key cur
    for i in "${!keys[@]}"; do
        key=${keys[$i]}
        if cur=$(current "$key"); then
            note "$key is $cur; restore: sysctl -w \"$key=$cur\""
            state_add "$(state_name)" "$key" "$cur"
        else
            note "$key: current value unreadable ($cur)"
        fi
        xin "$ns" sysctl -w "$key=${vals[$i]}"
    done
    note "next: $env_self$([ "$ns" != - ] && echo " --ns $ns") check <same values>"
}

down() {
    local f key val
    f=$(state_file "$(state_name)")
    if [ ! -r "$f" ]; then
        note "nothing recorded in $f (up has not run, or down has)"
        return
    fi
    while IFS='=' read -r key val; do
        [ -n "$key" ] || continue
        xin "$ns" sysctl -w "$key=$val"
    done <"$f"
    x rm -f "$f"
}

show() {
    local key cur
    for key in $known; do
        if cur=$(current "$key"); then echo "$key = $cur"; else echo "unavailable ($cur): $key"; fi
    done
}

check() {
    local i key cur want
    if [ "$ns" != - ] && ! ns_exists "$ns"; then fail "namespace $ns is absent"; finish; return; fi
    for i in "${!keys[@]}"; do
        key=${keys[$i]}
        want=$(squash "${vals[$i]}")
        if cur=$(current "$key"); then expect "$key" "$cur" "$want"; else unavail "$key" "$cur"; fi
    done
    finish
}

case "$cmd" in
    up) need_root up; up ;;
    down) need_root down; down ;;
    show) show ;;
    check) check ;;
esac
