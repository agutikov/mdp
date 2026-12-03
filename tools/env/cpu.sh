#!/usr/bin/env bash
# CPU frequency policy, platform profile, power source, SMT and isolation of the CPUs a run is pinned
# to. Read-only: this script NEVER changes the system, not even as root. `up` and `down` print the
# commands the owner runs (with the values to go back to); `show` reports; `check` fails when the
# machine is not in the state a sweep demands.
#
# Usage: cpu.sh [--dry-run] [--governor G] [--profile P] [--no-ac] [--turbo on|off] [--smt on|off]
#               [--isolated LIST] [--sender-cpu N] [--receiver-cpu N] [--app-cpu LIST] [--dev IF]
#               [--allow-unavailable] up | down | show | check
#   up      the commands that give the demanded state (governor, profile, turbo, SMT), the kernel
#           command line and the pin flags for the CPUs given, IRQ affinity notes for --dev, and the
#           `down` command that goes back to what is set now
#   down    the commands that go back: needs --governor and/or --profile (the values to return to,
#           as printed by `up`)
#   show    what is set now
#   check   exit 1 when a demanded item differs: the governor of every online CPU (default
#           performance, `any` to skip), the platform profile (default performance, `any` to skip),
#           the mains power on (--no-ac to skip), and when given --turbo, --smt, --isolated (every CPU
#           of LIST is in the kernel's isolated set), and for the pinned CPUs: online, distinct, not
#           hardware-thread siblings of each other
#
# A result of the benchmark suite is taken on AC power with the `performance` profile; the platform
# profile is the firmware's, the governor the cpufreq driver's. Both are set by the owner.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=tools/env/lib.sh
. "$here/lib.sh"

usage="usage: $env_self [--dry-run] [--governor G|any] [--profile P|any] [--no-ac] [--turbo on|off] [--smt on|off] [--isolated LIST] [--sender-cpu N] [--receiver-cpu N] [--app-cpu LIST] [--dev IF] [--allow-unavailable] up | down | show | check"
cmd=
governor=performance
profile=performance
governor_given=0
profile_given=0
need_ac=1
turbo=
smt=
isolated=
sender_cpu=
receiver_cpu=
app_cpu=
dev=

while [ $# -gt 0 ]; do
    opt=$1
    case "$opt" in
        --dry-run) env_dry=1 ;;
        --allow-unavailable) env_allow_unavail=1 ;;
        --no-ac) need_ac=0 ;;
        up | down | show | check) cmd=$opt ;;
        --governor | --profile | --turbo | --smt | --isolated | --sender-cpu | --receiver-cpu | --app-cpu | --dev)
            [ $# -ge 2 ] || die_usage "$opt needs a value"
            val=$2
            shift
            case "$opt" in
                --governor) governor=$val governor_given=1 ;;
                --profile) profile=$val profile_given=1 ;;
                --turbo | --smt)
                    case "$val" in on | off) ;; *) die_usage "$opt: on or off, not '$val'" ;; esac
                    if [ "$opt" = --turbo ]; then turbo=$val; else smt=$val; fi
                    ;;
                --isolated | --app-cpu)
                    [[ "$val" =~ ^[0-9]+([-,][0-9]+)*$ ]] || die_usage "$opt: a CPU list like 2-3,6, not '$val'"
                    if [ "$opt" = --isolated ]; then isolated=$val; else app_cpu=$val; fi
                    ;;
                --sender-cpu | --receiver-cpu)
                    is_uint "$val" || die_usage "$opt: a CPU number, not '$val'"
                    if [ "$opt" = --sender-cpu ]; then sender_cpu=$val; else receiver_cpu=$val; fi
                    ;;
                --dev) dev=$val ;;
            esac
            ;;
        *) die_usage "$usage" ;;
    esac
    shift
done
[ -n "$cmd" ] || die_usage "$usage"

cpu_dir="devices/system/cpu"

online_cpus() { expand_cpulist "$(sys_read "$cpu_dir/online")"; }

# Governor of each online CPU as "value xCOUNT" words; returns 1 with the reason in $gov_err.
governors() {
    local c g
    gov_err=
    gov_summary=
    gov_list=
    for c in $(online_cpus); do
        g=$(sys_read "$cpu_dir/cpu$c/cpufreq/scaling_governor")
        if [ -z "$g" ]; then
            gov_err="cpu$c has no cpufreq/scaling_governor (no cpufreq driver: a virtual machine, or the driver is off)"
            return 1
        fi
        gov_list+="$g"$'\n'
    done
    [ -n "$gov_list" ] || { gov_err="no online CPU list in $env_sys/$cpu_dir/online"; return 1; }
    gov_summary=$(sort <<<"${gov_list%$'\n'}" | uniq -c | awk '{ printf "%s%s x%s", sep, $2, $1; sep = ", " }')
}

# Platform profile file (firmware, then the class interface).
profile_path() {
    local p
    for p in firmware/acpi/platform_profile class/platform-profile/platform-profile-0/profile; do
        [ -r "$env_sys/$p" ] && { echo "$p"; return; }
    done
}

# AC state: "online", "offline" or nothing when there is no mains supply.
ac_state() {
    local d state=
    for d in "$env_sys"/class/power_supply/*; do
        [ -r "$d/type" ] && [ "$(head -n1 "$d/type")" = Mains ] || continue
        if [ "$(head -n1 "$d/online" 2>/dev/null || echo 0)" = 1 ]; then echo online; return; fi
        state=offline
    done
    echo "$state"
}

# The file that holds the turbo switch and what it means: "no_turbo" (1 = off) or "boost" (1 = on).
turbo_path() {
    if [ -r "$env_sys/$cpu_dir/intel_pstate/no_turbo" ]; then echo "$cpu_dir/intel_pstate/no_turbo"
    elif [ -r "$env_sys/$cpu_dir/cpufreq/boost" ]; then echo "$cpu_dir/cpufreq/boost"; fi
}

# Turbo: "on" or "off", nothing when the machine has no switch.
turbo_state() {
    local f v
    f=$(turbo_path)
    [ -n "$f" ] || return 0
    v=$(sys_read "$f")
    case "$f" in
        */no_turbo) if [ "$v" = 1 ]; then echo off; else echo on; fi ;;
        *) if [ "$v" = 1 ]; then echo on; else echo off; fi ;;
    esac
}

# The value to write into the turbo file of this machine to get $1 (on|off).
turbo_value() {
    case "$(turbo_path)" in
        */no_turbo) if [ "$1" = off ]; then echo 1; else echo 0; fi ;;
        *) if [ "$1" = off ]; then echo 0; else echo 1; fi ;;
    esac
}

smt_state() {
    case "$(sys_read "$cpu_dir/smt/active")" in
        1) echo on ;;
        0) echo off ;;
    esac
}

cmdline() { [ -r "$env_proc/cmdline" ] && cat "$env_proc/cmdline" || true; }

siblings_of() { sys_read "$cpu_dir/cpu$1/topology/thread_siblings_list"; }

pinned_cpus() { # the CPUs the pin options name, as words
    local c
    for c in $sender_cpu $receiver_cpu $(expand_cpulist "${app_cpu:-}"); do echo "$c"; done | sort -un | tr '\n' ' '
}

# ---- show ------------------------------------------------------------------------------------------

show() {
    local v p
    if governors; then
        echo "governor: $gov_summary (driver: $(sys_read "$cpu_dir/cpu0/cpufreq/scaling_driver"), available: $(sys_read "$cpu_dir/cpu0/cpufreq/scaling_available_governors"))"
    else
        echo "governor: unavailable ($gov_err)"
    fi
    v=$(sys_read "$cpu_dir/cpu0/cpufreq/energy_performance_preference")
    echo "energy_performance_preference (cpu0): ${v:-unavailable (not exposed by this driver)}"
    v=$(turbo_state)
    echo "turbo: ${v:-unavailable (neither intel_pstate/no_turbo nor cpufreq/boost exists)} ($(turbo_path))"
    v=$(smt_state)
    echo "smt: ${v:-unavailable (no $cpu_dir/smt/active)} (control: $(sys_read "$cpu_dir/smt/control"))"
    p=$(profile_path)
    if [ -n "$p" ]; then
        echo "platform profile: $(sys_read "$p") (choices: $(sys_read "${p}_choices"), file: $p)"
    else
        echo "platform profile: unavailable (no firmware/acpi/platform_profile)"
    fi
    v=$(ac_state)
    echo "ac: ${v:-unavailable (no mains power supply in class/power_supply: a desktop, or not reported)}"
    echo "isolated: '$(sys_read "$cpu_dir/isolated")', nohz_full: '$(sys_read "$cpu_dir/nohz_full")', online: $(sys_read "$cpu_dir/online")"
    echo "kernel command line: $(cmdline | grep -Eo '(isolcpus|nohz_full|rcu_nocbs|irqaffinity)=[^ ]*' | tr '\n' ' ')"
    for c in $sender_cpu $receiver_cpu; do echo "cpu$c: hardware-thread siblings $(siblings_of "$c")"; done
}

# ---- up / down: commands for the owner -------------------------------------------------------------

owner() { echo "run as root: $*"; }

plan_up() {
    local p v cur pinned list
    note "$env_self changes nothing: these are the commands the owner runs"
    if [ "$governor" != any ]; then
        owner "cpupower frequency-set -g $governor"
        note "without cpupower: echo $governor | tee /sys/$cpu_dir/cpu*/cpufreq/scaling_governor"
    fi
    p=$(profile_path)
    if [ "$profile" != any ]; then
        owner "echo $profile | tee /sys/${p:-firmware/acpi/platform_profile}"
        note "with power-profiles-daemon: powerprofilesctl set $profile"
    fi
    if [ -n "$turbo" ]; then
        owner "echo $(turbo_value "$turbo") | tee /sys/$(turbo_path)"
    fi
    if [ -n "$smt" ]; then owner "echo $smt | tee /sys/$cpu_dir/smt/control"; fi
    pinned=$(pinned_cpus)
    if [ -n "${pinned// /}" ]; then
        list=$(tr -s ' ' ',' <<<"${pinned% }")
        note "isolation of CPUs $list: kernel command line (bootloader, reboot): isolcpus=domain,managed_irq,$list nohz_full=$list rcu_nocbs=$list"
        note "pin flags: mdp_peer${sender_cpu:+ --cpu-sender $sender_cpu}${receiver_cpu:+ --cpu-receiver $receiver_cpu}${app_cpu:+ --cpu-app $app_cpu}; other programs: taskset -c $list COMMAND"
        note "check afterwards: $env_self --isolated $list${sender_cpu:+ --sender-cpu $sender_cpu}${receiver_cpu:+ --receiver-cpu $receiver_cpu} check"
    fi
    if [ -n "$dev" ]; then
        local irqs
        irqs=$(grep -w -- "$dev" "$env_proc/interrupts" 2>/dev/null | awk -F: '{ gsub(/ /, "", $1); print $1 }' | tr '\n' ' ' || true)
        if [ -n "${irqs// /}" ]; then
            note "IRQs of $dev: ${irqs% }; keep them off the pinned CPUs: echo HOUSEKEEPING-CPUS | tee /proc/irq/N/smp_affinity_list for each; stop irqbalance first (systemctl stop irqbalance) or it moves them back"
        else
            note "$dev has no IRQ lines in /proc/interrupts (lo and veth have none); a NIC's queues are listed there by name"
        fi
    fi
    cur=
    if governors; then cur="${cur} --governor ${gov_list%%$'\n'*}"; fi
    v=$(profile_path)
    if [ -n "$v" ]; then cur="${cur} --profile $(sys_read "$v")"; fi
    if [ -n "$turbo" ] && [ -n "$(turbo_state)" ]; then cur="${cur} --turbo $(turbo_state)"; fi
    if [ -n "$smt" ] && [ -n "$(smt_state)" ]; then cur="${cur} --smt $(smt_state)"; fi
    note "to go back to what is set now: $env_self$cur down"
}

plan_down() {
    local p
    if [ "$governor_given" -eq 0 ] && [ "$profile_given" -eq 0 ]; then
        die_usage "down: give the values to return to: --governor G and/or --profile P (up printed them)"
    fi
    note "$env_self changes nothing: these are the commands the owner runs"
    if [ "$governor_given" -eq 1 ]; then
        owner "cpupower frequency-set -g $governor"
        note "without cpupower: echo $governor | tee /sys/$cpu_dir/cpu*/cpufreq/scaling_governor"
    fi
    if [ "$profile_given" -eq 1 ]; then
        p=$(profile_path)
        owner "echo $profile | tee /sys/${p:-firmware/acpi/platform_profile}"
    fi
    if [ -n "$turbo" ]; then
        owner "echo $(turbo_value "$turbo") | tee /sys/$(turbo_path)"
    fi
    if [ -n "$smt" ]; then owner "echo $smt | tee /sys/$cpu_dir/smt/control"; fi
}

# ---- check -----------------------------------------------------------------------------------------

check() {
    local v p c list isolated_now
    if [ "$governor" != any ]; then
        if governors; then
            if [ "$(sort -u <<<"${gov_list%$'\n'}")" = "$governor" ]; then
                ok "governor $gov_summary"
            else
                fail "governor is $gov_summary, expected $governor on every online CPU; set it: cpupower frequency-set -g $governor (as root)"
            fi
        else
            unavail "governor" "$gov_err"
        fi
    fi
    if [ "$profile" != any ]; then
        p=$(profile_path)
        if [ -z "$p" ]; then
            unavail "platform profile" "no firmware/acpi/platform_profile"
        else
            v=$(sys_read "$p")
            if [ "$v" = "$profile" ]; then ok "platform profile $v"; else fail "platform profile is $v, expected $profile; set it: echo $profile | tee /sys/$p (as root)"; fi
        fi
    fi
    if [ "$need_ac" -eq 1 ]; then
        v=$(ac_state)
        case "$v" in
            online) ok "ac online" ;;
            offline) fail "ac is offline: on battery a measurement reads several times lower" ;;
            *) unavail "ac" "no mains power supply in class/power_supply" ;;
        esac
    fi
    if [ -n "$turbo" ]; then
        v=$(turbo_state)
        if [ -z "$v" ]; then unavail "turbo" "neither intel_pstate/no_turbo nor cpufreq/boost exists"; else expect "turbo" "$v" "$turbo"; fi
    fi
    if [ -n "$smt" ]; then
        v=$(smt_state)
        if [ -z "$v" ]; then unavail "smt" "no $cpu_dir/smt/active"; else expect "smt" "$v" "$smt"; fi
    fi
    if [ -n "$isolated" ]; then
        isolated_now=" $(expand_cpulist "$(sys_read "$cpu_dir/isolated")") "
        for c in $(expand_cpulist "$isolated"); do
            if [[ "$isolated_now" == *" $c "* ]]; then ok "cpu$c is isolated"; else fail "cpu$c is not in the kernel's isolated set ('$(sys_read "$cpu_dir/isolated")')"; fi
        done
    fi
    list=" $(online_cpus) "
    for c in $(pinned_cpus); do
        if [[ "$list" == *" $c "* ]]; then ok "cpu$c is online"; else fail "cpu$c is not online"; fi
    done
    if [ -n "$sender_cpu" ] && [ -n "$receiver_cpu" ]; then
        if [ "$sender_cpu" = "$receiver_cpu" ]; then
            fail "sender and receiver are pinned to the same cpu$sender_cpu"
        else
            v=" $(expand_cpulist "$(siblings_of "$sender_cpu")") "
            if [ "$v" = "  " ]; then
                unavail "sender/receiver siblings" "no topology/thread_siblings_list"
            elif [[ "$v" == *" $receiver_cpu "* ]]; then
                fail "cpu$sender_cpu and cpu$receiver_cpu are hardware-thread siblings (one core)"
            else
                ok "cpu$sender_cpu and cpu$receiver_cpu are on different cores"
            fi
        fi
    fi
    finish
}

case "$cmd" in
    up) plan_up ;;
    down) plan_down ;;
    show) show ;;
    check) check ;;
esac
