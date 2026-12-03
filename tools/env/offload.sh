#!/usr/bin/env bash
# Segmentation and receive offloads of a device with `ethtool -K` (GSO, TSO, GRO, LRO, UDP GSO), read
# back with `ethtool -k`. Written for the owner (root); the agent only runs it with --dry-run. `show`
# works on lo without root where the kernel lets ethtool read it.
#
# Usage: offload.sh [--dry-run] [--on WHERE] [--all on|off] [--set FEATURE=on|off]... [--allow-unavailable] up | down | show | check
#   WHERE     pair (default: both ends of netns.sh), a, b, lo, NS:DEV
#   FEATURE   gso, tso, gro, lro, udp-gso (ethtool's tx-udp-segmentation)
#   --all V   gso, tso and gro at V
#   up        prints each feature's current value and the command that restores it, records the first
#             value seen in $MDP_ENV_STATE (default /run/mdp-env), then ethtool -K on every device
#   down      ethtool -K with the recorded values, then forgets them
#   show      the features of every device (all of them are read, the ones above are marked)
#   check     compares the features given with the device's (exit 1 on a difference; a feature the
#             device marks [fixed] cannot be changed and differs when it is not the asked value)
#
# Offloads change what a "packet" is for tc netem and for the socket's send path: this host's
# defaults are GSO/TSO/GRO on. A veth end takes all of these; lo has some fixed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--on pair|a|b|lo|NS:DEV] [--all on|off] [--set FEATURE=on|off]... [--allow-unavailable] up | down | show | check"
where=pair
cmd=
declare -A want=()
order=()

# ethtool -k's label and -K's name of each feature
label_of() {
    case "$1" in
        gso) echo generic-segmentation-offload ;;
        tso) echo tcp-segmentation-offload ;;
        gro) echo generic-receive-offload ;;
        lro) echo large-receive-offload ;;
        udp-gso) echo tx-udp-segmentation ;;
        *) die_usage "unknown feature '$1' (gso, tso, gro, lro, udp-gso)" ;;
    esac
}
name_of() { if [ "$1" = udp-gso ]; then echo tx-udp-segmentation; else echo "$1"; fi; }

want_feature() { # want_feature FEATURE on|off
    label_of "$1" >/dev/null
    case "$2" in on | off) ;; *) die_usage "$1: '$2' is not on or off" ;; esac
    if [ -z "${want[$1]:-}" ]; then order+=("$1"); fi
    want[$1]=$2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) env_dry=1 ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        up | down | show | check) cmd=$1 ;;
        --on) [ $# -ge 2 ] || die_usage "$usage"; where=$2; shift ;;
        --all)
            [ $# -ge 2 ] || die_usage "$usage"
            for f in gso tso gro; do want_feature "$f" "$2"; done
            shift
            ;;
        --set)
            [ $# -ge 2 ] || die_usage "$usage"
            [[ "$2" == *=* ]] || die_usage "--set: FEATURE=on|off, not '$2'"
            want_feature "${2%%=*}" "${2#*=}"
            shift
            ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"
if [ "${#order[@]}" -eq 0 ] && { [ "$cmd" = up ] || [ "$cmd" = check ]; }; then die_usage "$cmd: no feature given (--all on|off, --set gso=off, ...)"; fi

# features_of NS DEV: the output of ethtool -k; returns 1 with the reason in $feat_err when unreadable.
features_of() {
    local out
    feat_err=
    if ! command -v ethtool >/dev/null 2>&1; then
        feat_err="ethtool is not installed"
        return 1
    fi
    if ! out=$(in_ns "$1" ethtool -k "$2" 2>&1); then
        feat_err=${out%%$'\n'*}
        return 1
    fi
    feat_out=$out
}

# value_of FEATURE: "on", "off", with " [fixed]" when the device cannot change it, from $feat_out.
value_of() {
    awk -v l="$(label_of "$1"): " 'index($0, l) == 1 { sub(l, ""); sub(/ +$/, ""); print; exit }' <<<"$feat_out"
}

each_target() {
    local ns dev
    while read -r ns dev; do "$1" "$ns" "$dev"; done < <(env_targets "$where")
}

state_name() { echo "offload-$(if [ "$1" = - ]; then echo host; else echo "$1"; fi)-$2"; }

up_one() {
    local ns=$1 dev=$2 f cur args=() name
    name=$(state_name "$ns" "$dev")
    if features_of "$ns" "$dev"; then
        for f in "${order[@]}"; do
            cur=$(value_of "$f")
            if [ -z "$cur" ]; then
                note "$(target_name "$ns" "$dev"): $f: the device does not report $(label_of "$f")"
                args+=("$(name_of "$f")" "${want[$f]}")
                continue
            fi
            note "$(target_name "$ns" "$dev"): $f is ${cur}; restore: ethtool -K $dev $(name_of "$f") ${cur%% *}"
            state_add "$name" "$f" "${cur%% *}"
            if [[ "$cur" == *"[fixed]"* ]]; then
                note "$(target_name "$ns" "$dev"): $f is fixed at ${cur%% *}: ethtool cannot change it (check will say so)"
                continue
            fi
            args+=("$(name_of "$f")" "${want[$f]}")
        done
    else
        note "$(target_name "$ns" "$dev"): current values unreadable ($feat_err); restore with: $0 --on $where down"
        for f in "${order[@]}"; do args+=("$(name_of "$f")" "${want[$f]}"); done
    fi
    if [ "${#args[@]}" -gt 0 ]; then xin "$ns" ethtool -K "$dev" "${args[@]}"; fi
}

down_one() {
    local ns=$1 dev=$2 f args=() key val
    f=$(state_file "$(state_name "$ns" "$dev")")
    if [ ! -r "$f" ]; then
        note "$(target_name "$ns" "$dev"): nothing recorded in $f (up has not run, or down has)"
        return
    fi
    while IFS='=' read -r key val; do
        [ -n "$key" ] || continue
        args+=("$(name_of "$key")" "$val")
    done <"$f"
    xin "$ns" ethtool -K "$dev" "${args[@]}"
    x rm -f "$f"
}

show_one() {
    local ns=$1 dev=$2
    echo "== $(target_name "$ns" "$dev") =="
    if features_of "$ns" "$dev"; then
        echo "$feat_out"
    else
        echo "unavailable ($feat_err): $(target_name "$ns" "$dev")"
    fi
}

check_one() {
    local ns=$1 dev=$2 f cur name
    name=$(target_name "$ns" "$dev")
    if ! ns_exists "$ns"; then fail "$name: namespace absent"; return; fi
    if ! features_of "$ns" "$dev"; then
        unavail "$name" "$feat_err"
        return
    fi
    for f in "${order[@]}"; do
        cur=$(value_of "$f")
        if [ -z "$cur" ]; then
            unavail "$name: $f" "the device does not report $(label_of "$f")"
        elif [ "${cur%% *}" = "${want[$f]}" ]; then
            ok "$name: $f ${cur}"
        elif [[ "$cur" == *"[fixed]"* ]]; then
            fail "$name: $f is ${cur%% *} and fixed, expected ${want[$f]} (the device cannot change it)"
        else
            fail "$name: $f is ${cur}, expected ${want[$f]}"
        fi
    done
}

case "$cmd" in
    up)
        need_root up
        each_target up_one
        note "next: $env_self --on $where check <same features>"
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
