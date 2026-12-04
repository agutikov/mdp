#!/usr/bin/env bash
# F-046 witness (against the current tree): one-way 1 KiB messages, 4 CPUs (the profile jobs `oneway_cores4` and
# `oneway_cores4_delivered1`, tools/profile/configs.toml; the second differs by the key delivered_repeats=1 only). The responder's send thread
# spends nearly all its samples in receiver_window::poll (the confirmation schedule), and the rate with one repeat is a good deal above the
# rate with the default five. The profile folders go to a scratch directory that is removed. Takes about two minutes. Needs the benchmark build
# (tools/bench_build.sh, with BENCH_CPP_ARGS="-g") and `perf` allowed for a user process; a host on battery or in a low-power profile sets the
# jobs aside (the witness then says so: take it again).
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f046.XXXXXX)
trap 'rm -rf "$d"' EXIT
for c in oneway_cores4 oneway_cores4_delivered1; do
    python3 "$root/tools/profile/profile.py" run "$c" --out "$d/$c" --no-allocs --no-syscalls --record-seconds 3 >/dev/null 2>&1 || true
done
python3 -I - "$d" <<'P'
import json, os, sys
d = sys.argv[1]
def load(c):
    f = os.path.join(d, c, "profile.json")
    return json.load(open(f)) if os.path.exists(f) else None
base, one = load("oneway_cores4"), load("oneway_cores4_delivered1")
if not base or not one:
    print("a job did not finish (set aside, failed, or no perf): take it again")
    sys.exit(0)
inc = dict(base["threads_top"]["resp/mdp-send"]["inclusive"])
poll = inc.get("mdp::receiver_window::poll", 0.0)
rb, r1 = base["window_rates"]["stat"], one["window_rates"]["stat"]
print("responder send thread: more than 80 percent of its samples in receiver_window::poll: %s" % ("yes" if poll > 80 else "no"))
print("rate with delivered_repeats=1 at least 1.3 times the rate with the default: %s" % ("yes" if r1 >= 1.3 * rb else "no"))
P
