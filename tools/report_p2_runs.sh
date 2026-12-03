#!/usr/bin/env bash
# Takes every run the phase report of P2 (plans/m0-poc/p2-metrics/report.md) shows, from one command:
#   tools/report_p2_runs.sh OUT [BUILD]     BUILD (default build) is a release build of this tree; build/alloc and
#                                           build/mutation are used for sections 6 and 10 when they exist
# Writes the run records to OUT/r1 ... OUT/r6 (docs/run-record.md) and the whole output to stdout; every command is
# echoed with a leading "+". Runs unpinned on loopback. Writes nothing outside OUT. Before any number is a result
# the owner's rule applies (AC and the performance profile): the first lines print what this host is.
# Nothing here needs root; nothing changes the host.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?usage: report_p2_runs.sh OUT [BUILD]}
build=${2:-build}
cd "$root"
mkdir -p "$out"
peer=$build/src/peer/mdp_peer
H=latency_histograms=true,recovery_histograms=true
section() { printf '\n######## %s\n' "$*"; }
run() { printf '+ %s\n' "$*"; "$@"; }
rc() { run python3 tools/collect/run_collected.py "$peer" --build-dir "$build" "$@"; }
table() { printf '+ tools/metrics_table.py %s\n' "$*"; python3 tools/metrics_table.py "$@"; }

section "0 host"
printf 'ac online: %s; platform_profile: %s; governor: %s; perf_event_paranoid: %s; CLK_TCK: %s\n' \
    "$(cat /sys/class/power_supply/ACAD/online 2>/dev/null || echo unknown)" \
    "$(cat /sys/firmware/acpi/platform_profile 2>/dev/null || echo unknown)" \
    "$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo unknown)" \
    "$(cat /proc/sys/kernel/perf_event_paranoid)" "$(getconf CLK_TCK)"
if [ "$(cat /sys/firmware/acpi/platform_profile 2>/dev/null)" != performance ]; then
    echo "NOT performance: every number below is orientation only, profile=$(cat /sys/firmware/acpi/platform_profile 2>/dev/null || echo unknown)"
fi

section "1 headline: 4 KiB request/response, 16 open, no loss (R1)"
rc --out "$out/r1" --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config $H
table "$out/r1" --peer sender
table "$out/r1" --peer receiver

section "2 one way: 1 KiB, 256 open, message trace on (R2)"
rc --out "$out/r2" --count 50000 --size 1KiB --outstanding 256 --pattern uni --config $H,message_trace_capacity=64
table "$out/r2" --peer sender --page 01 02 03 04
table "$out/r2" --peer receiver --page 01 02 03 04 11 13

section "3 loss: 1 % of the datagrams dropped at each end (R3)"
rc --out "$out/r3" --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config $H \
    --sender-args "--drop-rate 0.01 --seed 3" --receiver-args "--drop-rate 0.01 --seed 7"
table "$out/r3" --peer sender --page 02 03 05 06 07

section "4 a burst of 20 datagrams lost: recovery of the requests (R4)"
rc --out "$out/r4" --count 20000 --size 4KiB --outstanding 16 --pattern reqresp --config $H \
    --sender-args "--script drop@5000x20"
table "$out/r4" --peer sender --page 03 05 06 07

section "5 open loop, 4000 requests per second: latency from the intended send time (R5)"
rc --out "$out/r5" --count 10000 --size 4KiB --pattern reqresp --config $H --sender-args "--rate 4000msg/s"
table "$out/r5" --peer sender --page 03 04

section "6 allocations (the counting allocator build, R6)"
if [ -f build/alloc/src/peer/mdp_peer ]; then
    run python3 tools/collect/run_collected.py build/alloc/src/peer/mdp_peer --alloc-lib build/alloc/tests/libmdp_count_allocs.so \
        --out "$out/r6" --count 20000 --size 4KiB --outstanding 16 --pattern reqresp
    table "$out/r6" --peer sender --page 08
    table "$out/r6" --peer receiver --page 08
else
    echo "build/alloc is not built (meson setup build/alloc -Dcount_allocs=true): the allocation metric is unavailable in this report"
fi

section "7 fairness: three senders with 1, 4 and 16 requests open against one receiver, 3 s"
f=$out/fair; mkdir -p "$f"
printf '+ %s --listen 127.0.0.1:19400 --expect-sources 3 --log-level warn --json %s/rx.json\n' "$peer" "$f"
"$peer" --listen 127.0.0.1:19400 --expect-sources 3 --log-level warn --json "$f/rx.json" >"$f/rx.txt" 2>&1 &
sleep 0.5
for o in 1 4 16; do
    printf '+ %s --listen 127.0.0.1:0 --dest 127.0.0.1:19400 --size 4KiB --duration 3s --outstanding %s --log-level warn --json %s/tx%s.json\n' "$peer" "$o" "$f" "$o"
    "$peer" --listen 127.0.0.1:0 --dest 127.0.0.1:19400 --size 4KiB --duration 3s --outstanding "$o" --log-level warn --json "$f/tx$o.json" >"$f/tx$o.txt" 2>&1 &
done
wait
python3 - "$f/rx.json" <<'P'
import json, sys
d = json.load(open(sys.argv[1]))
xs = sorted(x["received"] for x in d["sources"] if x["stream"] == "data")
print("messages received per source:", xs, "sources", d["rx_sources"], "verified", d["rx_verified"], d["primary_label"])
print("jain index %.4f (1 is equal, 1/n = %.4f is one source takes all)" % (sum(xs) ** 2 / (len(xs) * sum(x * x for x in xs)), 1 / len(xs)))
P

section "8 stop sequence: the receiver stops after 1 s while the sender sends for 3 s"
s=$out/stop; mkdir -p "$s"
printf '+ %s --listen 127.0.0.1:19401 --duration 1s --log-level warn --json %s/rx.json\n' "$peer" "$s"
"$peer" --listen 127.0.0.1:19401 --duration 1s --log-level warn --json "$s/rx.json" >"$s/rx.txt" 2>&1 &
sleep 0.3
printf '+ %s --listen 127.0.0.1:19402 --dest 127.0.0.1:19401 --size 4KiB --duration 3s --outstanding 16 --log-level warn --json %s/tx.json\n' "$peer" "$s"
"$peer" --listen 127.0.0.1:19402 --dest 127.0.0.1:19401 --size 4KiB --duration 3s --outstanding 16 --log-level warn --json "$s/tx.json" >"$s/tx.txt" 2>&1
echo "sender exit status $?"
wait
python3 - "$s/rx.json" "$s/tx.json" <<'P'
import json, sys
for name, path in zip(("receiver", "sender"), sys.argv[1:]):
    j = json.load(open(path))
    c = j["stats"]["counters"]
    keep = {k: v for k, v in c.items() if v and ("refus" in k or "closing" in k or "dropped_at_stop" in k)}
    print("%s: exit_status %d, messages sent %d, confirmed %d, refused %d, verified at the receiving application %d" % (
        name, j["exit_status"], j["tx_messages"], j["tx_confirmed"], j["tx_refused"], j["rx_verified"]))
    print("  counters:", keep)
P
for f in rx tx; do sed -n '/^summary/,$p' "$s/$f.txt" | grep -E "sent |verdicts|FAILED"; done

section "9 MTU guard: the block size against the MTU of the interface and of the route"
src=$(ip -4 route get 192.0.2.1 2>/dev/null | grep -o 'src [0-9.]*' | cut -d' ' -f2)
via=$(ip -4 route get 192.0.2.1 2>/dev/null | grep -o 'via [0-9.]*' | cut -d' ' -f2)
dev=$(ip -4 route get 192.0.2.1 2>/dev/null | grep -o 'dev [a-z0-9]*' | cut -d' ' -f2)
if [ -n "$src" ] && [ -n "$via" ]; then
    echo "interface $dev address $src, gateway $via: $(ip link show "$dev" | grep -o 'mtu [0-9]*')"
    printf '+ %s --listen %s:0 --block-size 4KiB --log-level warn      (bound to the interface: the context cannot work on it)\n' "$peer" "$src"
    "$peer" --listen "$src:0" --block-size 4KiB --log-level warn 2>&1 | sed 's/^\[[^]]*\] //'; echo "exit status ${PIPESTATUS[0]}"
    printf '+ %s --dest %s:9000 --block-size 4KiB --count 10 --log-level warn      (any address: the route to the destination is too small)\n' "$peer" "$via"
    "$peer" --dest "$via:9000" --block-size 4KiB --count 10 --log-level warn 2>&1 | grep -v "buffer" | sed 's/^\[[^]]*\] //'; echo "exit status ${PIPESTATUS[0]}"
else
    echo "no route to a network other than loopback: the demonstration needs an interface with a smaller MTU; the namespace script tools/env/mtu_netns.sh is the owner's"
fi
printf '+ meson test -C %s mtu\n' "$build"; meson test -C "$build" mtu 2>&1 | grep -E "^(Ok|Fail)|mdp:mtu"

section "10 mutations: each switch of the test build is caught by its verdict"
if [ -f build/mutation/src/peer/mdp_peer ]; then
    run python3 tests/mutation/run_mutations.py build/mutation/src/peer/mdp_peer
    run tools/check_no_mutations.sh "$build" build/mutation
else
    echo "build/mutation is not built (meson setup build/mutation -Dmutations=true)"
fi
