#!/usr/bin/env bash
# tc netem on the egress of a device: loss (uniform, Gilbert, Gilbert-Elliott, bursts), delay and jitter
# (or a round-trip time), duplication, reordering, a rate limit. Written for the owner (root); the agent
# only runs it with --dry-run. `show` and `check` on lo (the host's loopback) need no root.
#
# Usage: netem.sh [--dry-run] [--on WHERE] [parameters] [--allow-unavailable] up | down | show | check
#   WHERE   pair (default: both ends of netns.sh), a, b, lo (the loopback of this namespace), NS:DEV
#   up      tc qdisc replace dev DEV root netem ... on every device of WHERE (idempotent)
#   down    deletes the root netem qdisc of every device of WHERE that has one
#   show    tc -s qdisc of every device of WHERE, and the parameters read from it
#   check   reads each device's root qdisc back with `tc -s qdisc show` and compares every parameter
#           with the one asked for (exit 1 on a difference). Without parameters it demands that no
#           netem qdisc is there: the clean path a sweep without impairment needs.
#
# Parameters (each device impairs what it sends; both ends of a pair carry the same, so a path
# property that is per direction is applied to both directions):
#   --loss PCT[:CORR]             uniform random loss, percent, optional correlation percent
#   --gilbert P:R                 Gilbert loss: good->bad P %, bad->good R %, every packet in the bad
#                                 state lost, none in the good state (loss gemodel P R 100 0)
#   --gemodel P:R:LB:LG           Gilbert-Elliott: as above, with LB % loss in the bad and LG % in the
#                                 good state
#   --burst-loss PCT:LEN          a Gilbert model with mean loss PCT % and mean burst length LEN packets:
#                                 R = 100 / LEN, P = R * PCT / (100 - PCT) (percent)
#   --delay TIME[:JITTER[:CORR]]  one-way delay per device, TIME as 10ms, 100us, 0.5ms (bare: ms)
#   --rtt TIME[:JITTER[:CORR]]    round-trip time: a delay of TIME/2 on each device (use on pair or lo)
#   --duplicate PCT[:CORR]
#   --reorder PCT[:CORR]          needs a delay: the reordered packets skip it
#   --rate RATE                   NUMBER of bit, kbit, mbit or gbit
#   --limit PACKETS               the qdisc's queue length (tc's default 1000)
# At most one of --loss, --gilbert, --gemodel, --burst-loss; not both --delay and --rtt.
#
# netem acts on the packets the device is handed: with GSO/TSO on, a "packet" is a super-packet of
# many datagrams; turn those off (offload.sh) when the loss per datagram matters.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--on pair|a|b|lo|NS:DEV] [--loss PCT[:CORR] | --gilbert P:R | --gemodel P:R:LB:LG | --burst-loss PCT:LEN] [--delay|--rtt TIME[:JITTER[:CORR]]] [--duplicate PCT[:CORR]] [--reorder PCT[:CORR]] [--rate RATE] [--limit N] [--allow-unavailable] up | down | show | check"
where=pair
cmd=
loss_kind=none loss=0 loss_corr=0 gem_p=0 gem_r=0 gem_h=0 gem_k=0
delay= jitter= delay_corr=
dup=0 dup_corr=0 reorder=0 reorder_corr=0
rate= limit=

set_loss() {
    [ "$loss_kind" = none ] || die_usage "$1: only one loss model (--loss, --gilbert, --gemodel, --burst-loss)"
}

while [ $# -gt 0 ]; do
    opt=$1
    case "$opt" in
        --dry-run) env_dry=1 ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        up | down | show | check) cmd=$opt ;;
        --on | --loss | --gilbert | --gemodel | --burst-loss | --delay | --rtt | --duplicate | --reorder | --rate | --limit)
            [ $# -ge 2 ] || die_usage "$opt needs a value"
            val=$2
            shift
            case "$opt" in
                --on) where=$val ;;
                --loss)
                    set_loss "$opt"
                    IFS=: read -r a b <<<"$val"
                    need_percent "$opt" "$a"
                    loss_kind=random loss=$a loss_corr=${b:-0}
                    [ -z "$b" ] || need_percent "$opt" "$b"
                    ;;
                --gilbert | --gemodel)
                    set_loss "$opt"
                    IFS=: read -r a b c d <<<"$val"
                    [ -n "$b" ] || die_usage "$opt: P:R needed"
                    if [ "$opt" = --gilbert ]; then c=100 d=0; fi
                    for v in "$a" "$b" "${c:-x}" "${d:-x}"; do need_percent "$opt" "$v"; done
                    loss_kind=gemodel gem_p=$a gem_r=$b gem_h=$c gem_k=$d
                    ;;
                --burst-loss)
                    set_loss "$opt"
                    IFS=: read -r a b <<<"$val"
                    need_percent "$opt" "$a"
                    is_number "${b:-x}" || die_usage "$opt: PCT:LEN, LEN the mean burst length in packets"
                    awk -v l="$a" -v n="$b" 'BEGIN { exit !(l < 100 && l > 0 && n >= 1) }' || die_usage "$opt: PCT must be in (0, 100) and LEN >= 1"
                    loss_kind=gemodel gem_h=100 gem_k=0
                    gem_r=$(awk -v n="$b" 'BEGIN { printf "%.4f", 100 / n }')
                    gem_p=$(awk -v l="$a" -v n="$b" 'BEGIN { printf "%.4f", (100 / n) * l / (100 - l) }')
                    ;;
                --delay | --rtt)
                    [ -z "$delay" ] || die_usage "only one of --delay and --rtt"
                    IFS=: read -r a b c <<<"$val"
                    delay=$(tc_time "$opt" "$a")
                    if [ "$opt" = --rtt ]; then
                        delay=$(awk -v u="$(time_us "$delay")" 'BEGIN { h = u / 2; if (h >= 1000 && h % 1000 == 0) printf "%dms", h / 1000; else printf "%.6gus", h }')
                    fi
                    [ -z "$b" ] || jitter=$(tc_time "$opt" "$b")
                    if [ -n "$c" ]; then need_percent "$opt" "$c"; delay_corr=$c; fi
                    ;;
                --duplicate)
                    IFS=: read -r a b <<<"$val"
                    need_percent "$opt" "$a"
                    dup=$a dup_corr=${b:-0}
                    ;;
                --reorder)
                    IFS=: read -r a b <<<"$val"
                    need_percent "$opt" "$a"
                    reorder=$a reorder_corr=${b:-0}
                    ;;
                --rate)
                    [[ "$val" =~ ^[0-9]+(\.[0-9]+)?(bit|kbit|mbit|gbit)$ ]] || die_usage "--rate: '$val' is not NUMBER of bit, kbit, mbit or gbit"
                    rate=$val
                    ;;
                --limit)
                    is_uint "$val" && [ "$val" -ge 1 ] || die_usage "--limit: '$val' is not a packet count"
                    limit=$val
                    ;;
            esac
            ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"
if awk -v r="$reorder" 'BEGIN { exit !(r > 0) }' && [ -z "$delay" ]; then die_usage "--reorder needs --delay or --rtt (a reordered packet skips the delay)"; fi
[ "$loss_kind" != none ] || [ -n "$delay" ] || [ "$dup" != 0 ] || [ "$reorder" != 0 ] || [ -n "$rate" ] || [ -n "$limit" ] || clean=1
clean=${clean:-0}
if [ "$cmd" = up ] && [ "$clean" -eq 1 ]; then die_usage "up: no parameter given; 'down' makes the path clean"; fi

# The arguments of tc after "netem": the one place the parameters become a command (up) and the same
# variables give the expected read-back (check).
netem_args() {
    [ -z "$limit" ] || printf '%s ' limit "$limit"
    if [ -n "$delay" ]; then
        printf '%s ' delay "$delay"
        if [ -n "$jitter" ] || [ -n "$delay_corr" ]; then printf '%s ' "${jitter:-0ms}"; fi
        if [ -n "$delay_corr" ]; then printf '%s ' "${delay_corr}%"; fi
    fi
    case "$loss_kind" in
        random)
            printf '%s ' loss random "${loss}%"
            if [ "$loss_corr" != 0 ]; then printf '%s ' "${loss_corr}%"; fi
            ;;
        gemodel) printf '%s ' loss gemodel "${gem_p}%" "${gem_r}%" "${gem_h}%" "${gem_k}%" ;;
    esac
    if [ "$dup" != 0 ]; then
        printf '%s ' duplicate "${dup}%"
        if [ "$dup_corr" != 0 ]; then printf '%s ' "${dup_corr}%"; fi
    fi
    if [ "$reorder" != 0 ]; then
        printf '%s ' reorder "${reorder}%"
        if [ "$reorder_corr" != 0 ]; then printf '%s ' "${reorder_corr}%"; fi
    fi
    [ -z "$rate" ] || printf '%s ' rate "$rate"
}

# The expected read-back as key=value lines (percent as numbers, time in microseconds, rate in bit/s).
# Absent parameters are absent keys; limit counts only when asked for (tc always prints one).
netem_expect() {
    [ -z "$limit" ] || echo "limit=$limit"
    if [ -n "$delay" ]; then
        echo "delay=$(time_us "$delay")"
        echo "jitter=$(time_us "${jitter:-0us}")"
        echo "delay_corr=${delay_corr:-0}"
    fi
    case "$loss_kind" in
        random)
            echo "loss=$loss"
            echo "loss_corr=$loss_corr"
            ;;
        gemodel)
            echo "gem_p=$gem_p"
            echo "gem_r=$gem_r"
            echo "gem_h=$gem_h"
            echo "gem_k=$gem_k"
            ;;
    esac
    if [ "$dup" != 0 ]; then echo "duplicate=$dup"; echo "duplicate_corr=$dup_corr"; fi
    if [ "$reorder" != 0 ]; then echo "reorder=$reorder"; echo "reorder_corr=$reorder_corr"; fi
    if [ -n "$rate" ]; then
        awk -v r="$rate" 'BEGIN { u = 1; if (r ~ /kbit$/) u = 1e3; else if (r ~ /mbit$/) u = 1e6; else if (r ~ /gbit$/) u = 1e9; sub(/[a-z]+$/, "", r); printf "rate=%.10g\n", r * u }'
    fi
}

# The first (root) netem line of `tc qdisc show` as the same key=value lines. tc prints, for example:
#   qdisc netem 8001: root refcnt 2 limit 1000 delay 10ms  2ms 25% loss 1% 25% duplicate 1% reorder 25% 50% rate 10Mbit
#   qdisc netem 8001: root refcnt 2 limit 1000 loss gemodel p 1.3158% r 25% 1-h 100% 1-k 0%
netem_parse() {
    awk '
    function us(t,   v) { v = t + 0; if (t ~ /us$/) return v; if (t ~ /ms$/) return v * 1000; if (t ~ /s$/) return v * 1000000; return v }
    function pct(t) { return t + 0 }
    function istime(t) { return t ~ /^[0-9.]+(us|ms|s)$/ }
    function ispct(t) { return t ~ /^[0-9.]+%$/ }
    $1 == "qdisc" && $2 == "netem" && $4 == "root" && !done {
        done = 1
        for (i = 5; i <= NF; i++) {
            t = $i
            if (t == "limit") { print "limit=" $(i + 1); i++ }
            else if (t == "delay") {
                print "delay=" us($(i + 1)); i++; j = 0; c = 0
                if (istime($(i + 1))) { j = us($(i + 1)); i++ }
                if (ispct($(i + 1))) { c = pct($(i + 1)); i++ }
                print "jitter=" j; print "delay_corr=" c
            }
            else if (t == "loss") {
                if ($(i + 1) == "gemodel") {
                    print "gem_p=" pct($(i + 3)); print "gem_r=" pct($(i + 5)); print "gem_h=" pct($(i + 7)); print "gem_k=" pct($(i + 9)); i += 9
                } else if ($(i + 1) == "state") { print "loss_state=1"; i = NF }
                else { print "loss=" pct($(i + 1)); i++; c = 0; if (ispct($(i + 1))) { c = pct($(i + 1)); i++ } print "loss_corr=" c }
            }
            else if (t == "duplicate" || t == "reorder" || t == "corrupt") {
                print t "=" pct($(i + 1)); i++; c = 0
                if (ispct($(i + 1))) { c = pct($(i + 1)); i++ }
                print t "_corr=" c
            }
            else if (t == "rate") {
                r = $(i + 1); v = r + 0
                if (r ~ /[Gg]bit/) v *= 1e9; else if (r ~ /[Mm]bit/) v *= 1e6; else if (r ~ /[Kk]bit/) v *= 1e3
                printf "rate=%.10g\n", v; i++
            }
            else if (t == "gap") { print "gap=" $(i + 1); i++ }
        }
    }'
}

# compare_kv NAME EXPECTED ACTUAL: "ok:" or "FAIL:" per parameter, tolerances: time 1.5 us, percent
# 0.005 points (tc keeps probabilities as 32-bit fractions), rate 0.5 %, limit and gap exact.
compare_kv() {
    awk -v name="$1" -v want="$2" -v have="$3" '
    function load(s, m,   n, a, i, kv) { n = split(s, a, "\n"); for (i = 1; i <= n; i++) if (a[i] != "") { split(a[i], kv, "="); m[kv[1]] = kv[2] } }
    function close_to(k, e, a) {
        if (k == "delay" || k == "jitter") return (e - a) < 1.5 && (a - e) < 1.5
        if (k == "rate") return (e - a) <= 0.005 * e && (a - e) <= 0.005 * e
        if (k == "limit" || k == "gap") return e == a
        return (e - a) < 0.005 && (a - e) < 0.005
    }
    BEGIN {
        load(want, E); load(have, A)
        for (k in E) keys[k] = 1
        for (k in A) keys[k] = 1
        n = 0; for (k in keys) order[++n] = k
        for (i = 1; i <= n; i++) for (j = i + 1; j <= n; j++) if (order[j] < order[i]) { t = order[i]; order[i] = order[j]; order[j] = t }
        for (i = 1; i <= n; i++) {
            k = order[i]
            if (k in E && k in A) {
                if (close_to(k, E[k] + 0, A[k] + 0)) print "ok: " name ": " k " " A[k]; else print "FAIL: " name ": " k " is " A[k] ", expected " E[k]
            } else if (k in E) print "FAIL: " name ": " k " expected " E[k] " but tc shows none"
            else if (k == "limit") continue
            else print "FAIL: " name ": " k " is " A[k] " but none was asked for"
        }
    }'
}

root_qdisc_line() { # the root qdisc line of NS DEV, empty when unreadable
    in_ns "$1" tc -s qdisc show dev "$2" 2>&1 | awk '$1 == "qdisc" && $4 == "root" { print; exit }'
}

each_target() { # each_target FUNCTION: calls it with NS DEV for every device of WHERE
    local ns dev
    while read -r ns dev; do "$1" "$ns" "$dev"; done < <(env_targets "$where")
}

up_one() {
    local ns=$1 dev=$2
    if [ "$env_dry" -eq 0 ] && ! ns_exists "$ns"; then die_usage "namespace $ns is absent: run netns.sh up first"; fi
    # shellcheck disable=SC2046
    xin "$ns" tc qdisc replace dev "$dev" root netem $(netem_args)
}

has_netem() { in_ns "$1" tc qdisc show dev "$2" 2>/dev/null | grep -q '^qdisc netem .* root'; }

down_one() {
    local ns=$1 dev=$2
    if ! ns_exists "$ns"; then note "$(target_name "$ns" "$dev"): namespace absent"; return; fi
    if has_netem "$ns" "$dev"; then xin "$ns" tc qdisc del dev "$dev" root; else note "$(target_name "$ns" "$dev"): no netem qdisc"; fi
}

show_one() {
    local ns=$1 dev=$2 out
    echo "== $(target_name "$ns" "$dev") =="
    if ! out=$(in_ns "$ns" tc -s qdisc show dev "$dev" 2>&1); then
        echo "unavailable (${out%%$'\n'*}): $(target_name "$ns" "$dev")"
        return
    fi
    echo "$out"
    netem_parse <<<"$(awk '$1 == "qdisc" && $4 == "root" { print; exit }' <<<"$out")" | tr '\n' ' '
    echo
}

check_one() {
    local ns=$1 dev=$2 name line
    name=$(target_name "$ns" "$dev")
    if ! ns_exists "$ns"; then fail "$name: namespace absent"; return; fi
    if ! line=$(in_ns "$ns" tc -s qdisc show dev "$dev" 2>&1); then
        unavail "$name" "${line%%$'\n'*}"
        return
    fi
    line=$(awk '$1 == "qdisc" && $4 == "root" { print; exit }' <<<"$line")
    if [ "$clean" -eq 1 ]; then
        case "$line" in
            "qdisc netem"*) fail "$name: a netem qdisc is present ($line); remove it: sudo $0 --on $where down" ;;
            *) ok "$name: no netem qdisc (${line:-no root qdisc})" ;;
        esac
        return
    fi
    case "$line" in
        "qdisc netem"*) tally < <(compare_kv "$name" "$(netem_expect)" "$(netem_parse <<<"$line")") ;;
        *) fail "$name: no netem qdisc (${line:-no root qdisc}), expected: netem $(netem_args)" ;;
    esac
}

case "$cmd" in
    up)
        need_root up
        note "netem on $where: netem $(netem_args | sed 's/ $//')"
        each_target up_one
        note "next: $env_self --on $where check <same parameters>"
        ;;
    down)
        need_root down
        each_target down_one
        ;;
    show) each_target show_one ;;
    check)
        each_target check_one
        finish
        ;;
esac
