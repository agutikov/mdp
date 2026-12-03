#!/usr/bin/env bash
# The loopback environment: what a run on lo sees, read without root. Nothing here changes anything:
# lo needs no setup (to impair it use `netem.sh --on lo up`, offloads `offload.sh --on lo up`).
#
# Usage: loopback.sh [--dry-run] [--mtu N] [--qdisc NAME] [--allow-unavailable] [cpu.sh options] show | check
#   show    lo's address, MTU, queueing discipline and offloads, the socket buffer limits, and the CPU
#           policy (cpu.sh show)
#   check   exit 1 when lo's MTU is not N (default 65536), its root qdisc is not NAME (default
#           noqueue; a netem qdisc left on lo by an earlier experiment is named and fails the check),
#           or `cpu.sh check` fails (it takes the options of cpu.sh: --governor, --profile, --no-ac, ...);
#           offloads are listed as information; what cannot be read is "unavailable (reason)"
#   up, down  nothing to do on lo; they say so
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--mtu N] [--qdisc NAME] [--allow-unavailable] [cpu.sh options] show | check | up | down"
mtu=65536
qdisc=noqueue
cmd=
cpu_args=()
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) env_dry=1; cpu_args+=("$1") ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        show | check | up | down) cmd=$1 ;;
        --mtu) [ $# -ge 2 ] || die_usage "$usage"; mtu=$2; shift ;;
        --qdisc) [ $# -ge 2 ] || die_usage "$usage"; qdisc=$2; shift ;;
        --governor | --profile | --turbo | --smt | --isolated | --sender-cpu | --receiver-cpu | --app-cpu | --dev)
            [ $# -ge 2 ] || die_usage "$usage"
            cpu_args+=("$1" "$2")
            shift
            ;;
        --no-ac) cpu_args+=("$1") ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"

show() {
    local out
    echo "== lo =="
    in_ns - ip -br addr show dev lo || true
    in_ns - ip -o link show dev lo | sed 's/\\.*//' || true
    in_ns - tc -s qdisc show dev lo 2>&1 || echo "unavailable (tc failed)"
    "$here/offload.sh" --on lo show
    echo "== socket buffer limits =="
    "$here/sysctl.sh" show
    echo "== cpu =="
    "$here/cpu.sh" "${cpu_args[@]}" show
}

check() {
    local out line m rc=0
    if out=$(in_ns - ip -o link show dev lo 2>&1); then
        m=$(awk '{ for (i = 1; i < NF; i++) if ($i == "mtu") { print $(i + 1); exit } }' <<<"$out")
        expect "lo: MTU" "$m" "$mtu"
    else
        unavail "lo: MTU" "${out%%$'\n'*}"
    fi
    if out=$(in_ns - tc qdisc show dev lo 2>&1); then
        line=$(awk '$1 == "qdisc" && $4 == "root" { print; exit }' <<<"$out")
        case "$line" in
            "qdisc netem"*) fail "lo: a netem qdisc is on lo ($line); remove it: sudo $here/netem.sh --on lo down" ;;
            "qdisc $qdisc "*) ok "lo: root qdisc $qdisc" ;;
            *) fail "lo: root qdisc is '${line:-none}', expected $qdisc" ;;
        esac
    else
        unavail "lo: qdisc" "${out%%$'\n'*}"
    fi
    if out=$("$here/offload.sh" --on lo show 2>&1) && ! grep -q '^unavailable' <<<"$out"; then
        echo "info: lo offloads: $(grep -E '^(generic-segmentation-offload|tcp-segmentation-offload|generic-receive-offload|tx-udp-segmentation):' <<<"$out" | tr '\n' ' ')"
    else
        unavail "lo: offloads" "$(grep -m1 '^unavailable' <<<"$out" | sed 's/^unavailable (\(.*\)): .*/\1/')"
    fi
    "$here/cpu.sh" "${cpu_args[@]}" check || rc=$?
    case "$rc" in
        0) ;;
        1) fail "cpu.sh check differs (above)" ;;
        3) unavail "cpu" "cpu.sh could not read everything (above)" ;;
        *) return "$rc" ;;
    esac
    finish
}

case "$cmd" in
    up | down) note "lo needs no $cmd; netem.sh --on lo and offload.sh --on lo change it (root)" ;;
    show) show ;;
    check) check ;;
esac
