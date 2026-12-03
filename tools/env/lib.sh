# shellcheck shell=bash
# shellcheck disable=SC2034 # the variables are read by the scripts that source this file
# Shared helpers of the environment scripts in tools/env/ (sourced, never run).
#
# The scripts that change the system (netns.sh, netem.sh, offload.sh, sysctl.sh) are written for the
# owner to run as root. Each builds its commands in one place and runs every one of them through x(),
# which prints it with a leading "+" and, unless --dry-run, executes it: the dry-run listing and the
# real run are the same code path, so they cannot differ. Reads (show, check, the state read before a
# change) never go through x(): they change nothing and run without --dry-run too.
#
# Exit status of check: 0 the state holds, 1 it differs (a line starting "FAIL:"), 3 a part of it could
# not be read ("unavailable (reason): ..."; --allow-unavailable turns that into 0), 2 usage or missing
# root.
#
# Test hooks (tests/env/test_env_scripts.py): MDP_ENV_SYS (default /sys), MDP_ENV_PROC (default /proc)
# and MDP_ENV_STATE (default /run/mdp-env, where up records what down restores).

env_self=$(basename "$0")
env_dry=0
env_allow_unavail=0
env_sys=${MDP_ENV_SYS:-/sys}
env_proc=${MDP_ENV_PROC:-/proc}
env_state=${MDP_ENV_STATE:-/run/mdp-env}

# The two namespaces of netns.sh and the devices in them; netem.sh and offload.sh address them as
# "pair", "a" and "b".
env_ns_a=mdp-a
env_ns_b=mdp-b
env_ns_sw=mdp-sw
env_dev_a=mdp-a0
env_dev_b=mdp-b0
env_port_a=mdp-sa
env_port_b=mdp-sb
env_bridge=mdp-br
env_ip_a=10.78.0.1
env_ip_b=10.78.0.2

# A command: printed with a leading "+", run unless --dry-run.
x() {
    local a line=
    for a in "$@"; do
        if [[ "$a" == *[[:space:]]* ]]; then line+="'$a' "; else line+="$a "; fi
    done
    echo "+ ${line% }"
    if [ "$env_dry" -eq 0 ]; then "$@"; fi
}

# A command in a namespace ("-" is the current one).
xin() {
    local ns=$1
    shift
    if [ "$ns" = - ]; then x "$@"; else x ip netns exec "$ns" "$@"; fi
}

# A read in a namespace: runs even under --dry-run, changes nothing.
in_ns() {
    local ns=$1
    shift
    if [ "$ns" = - ]; then "$@"; else ip netns exec "$ns" "$@"; fi
}

note() { echo "# $*"; }

die_usage() {
    echo "$env_self: $*" >&2
    exit 2
}

need_root() {
    if [ "$env_dry" -eq 0 ] && [ "$(id -u)" -ne 0 ]; then
        echo "$env_self: $* needs root (run it with sudo), or use --dry-run to print the commands" >&2
        exit 2
    fi
}

# ---- results of check ------------------------------------------------------------------------------

env_ok=0
env_fail=0
env_na=0

ok() {
    echo "ok: $*"
    env_ok=$((env_ok + 1))
}

fail() {
    echo "FAIL: $*"
    env_fail=$((env_fail + 1))
}

unavail() { # unavail "what" "reason"
    echo "unavailable ($2): $1"
    env_na=$((env_na + 1))
}

# expect "what" actual wanted
expect() {
    if [ "$2" = "$3" ]; then ok "$1 ($2)"; else fail "$1: $2, expected $3"; fi
}

# Counts the lines "ok:" and "FAIL:" that a helper (an awk comparison) printed, and prints them.
tally() {
    local line
    while IFS= read -r line; do
        echo "$line"
        case "$line" in
            ok:*) env_ok=$((env_ok + 1)) ;;
            FAIL:*) env_fail=$((env_fail + 1)) ;;
        esac
    done
}

# The end of a check: one summary line and the exit status.
finish() {
    echo "$env_self check: $env_ok ok, $env_fail differ, $env_na unavailable"
    if [ "$env_fail" -gt 0 ]; then return 1; fi
    if [ "$env_na" -gt 0 ] && [ "$env_allow_unavail" -eq 0 ]; then return 3; fi
    return 0
}

# ---- reading the machine ---------------------------------------------------------------------------

# First line of a file, or nothing when it cannot be read.
sys_read() { # sys_read PATH-under-/sys
    local f="$env_sys/$1"
    [ -r "$f" ] && head -n1 "$f" || true
}

# The words of a CPU list ("2-3,6" -> 2 3 6).
expand_cpulist() {
    local part lo hi
    local -a parts
    IFS=, read -ra parts <<<"$1"
    for part in "${parts[@]}"; do
        [ -n "$part" ] || continue
        lo=${part%-*}
        hi=${part#*-}
        seq "$lo" "$hi"
    done | tr '\n' ' '
}

# One line, single spaces, no edges.
squash() { tr -s '[:space:]' ' ' <<<"$1" | sed 's/^ //; s/ $//'; }

# Numbers
is_number() { [[ "$1" =~ ^[0-9]+(\.[0-9]+)?$ ]]; }
is_uint() { [[ "$1" =~ ^[0-9]+$ ]]; }

# A percentage in 0..100 (validated, printed unchanged).
need_percent() { # need_percent OPTION VALUE
    is_number "$2" || die_usage "$1: '$2' is not a number (a percentage 0..100)"
    awk -v v="$2" 'BEGIN { exit !(v >= 0 && v <= 100) }' || die_usage "$1: $2 is outside 0..100"
}

# ---- where: namespaces and devices -----------------------------------------------------------------

# The "ns dev" pairs a --on value names: pair (both ends of netns.sh), a, b, lo (the loopback of this
# namespace), NS:DEV (NS "-" is this namespace).
env_targets() {
    case "$1" in
        pair)
            echo "$env_ns_a $env_dev_a"
            echo "$env_ns_b $env_dev_b"
            ;;
        a) echo "$env_ns_a $env_dev_a" ;;
        b) echo "$env_ns_b $env_dev_b" ;;
        lo) echo "- lo" ;;
        ?*:?*) echo "${1%%:*} ${1#*:}" ;;
        *) die_usage "--on: '$1' is not pair, a, b, lo or NS:DEV" ;;
    esac
}

ns_exists() {
    [ "$1" = - ] && return 0
    ip netns list 2>/dev/null | awk '{ print $1 }' | grep -qx -- "$1"
}

# Where a target lives, for messages.
target_name() { if [ "$1" = - ]; then echo "$2"; else echo "$1/$2"; fi; }

# ---- saved state (what up changed, so that down can restore it) ------------------------------------

state_file() { echo "$env_state/$1"; }

# Records KEY=VALUE once: a second up keeps the first (the original) value.
state_add() { # state_add NAME KEY VALUE
    local f
    f=$(state_file "$1")
    note "saved in $f: $2=$3 (kept if already recorded)"
    if [ "$env_dry" -eq 0 ]; then
        mkdir -p "$env_state"
        if ! grep -q -- "^$2=" "$f" 2>/dev/null; then echo "$2=$3" >>"$f"; fi
    fi
}

# ---- numbers with units (tc) -----------------------------------------------------------------------

# A time for tc: bare numbers are milliseconds.
tc_time() { # tc_time OPTION VALUE
    [[ "$2" =~ ^[0-9]+(\.[0-9]+)?(us|ms|s)?$ ]] || die_usage "$1: '$2' is not a time (NUMBER[us|ms|s], bare numbers are ms)"
    if [[ "$2" =~ [a-z]$ ]]; then echo "$2"; else echo "${2}ms"; fi
}

# A time in microseconds (integer or fraction).
time_us() {
    awk -v t="$1" 'BEGIN {
        if (t ~ /us$/) { sub(/us$/, "", t); u = 1 } else if (t ~ /ms$/) { sub(/ms$/, "", t); u = 1000 }
        else if (t ~ /s$/) { sub(/s$/, "", t); u = 1000000 } else u = 1000
        printf "%.6g\n", t * u }'
}
