#!/usr/bin/env bash
# F-052 witness (against the current tree): a command of a suite item that ends by SIGINT (what Ctrl-C does to a validation check, a sweep's runner, a capture) is seen by the suite
# as an exit status of -2, not 130: the suite takes it for a failure, runs the item once more and records it `failed`, instead of stopping (exit 130, state saved, the item to be
# taken again by --resume). The suite runs on the fixtures of tests/bench (stand-in programs, no measurement); the stand-in validation check waits until it is signalled (in its first invocation only), and the
# signal is sent to it alone (in a lane of --jobs the suite's own thread, not its main thread, is the one that waits, so the command's end is all it sees first).
# Takes a few seconds. Everything goes to a scratch directory that is removed.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f052.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 -I - "$root" "$d" <<'PY'
import json, os, signal, subprocess, sys, time
root, d = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tests", "bench"), os.path.join(root, "tools", "bench")]
import test_suite as ts
fx = ts.Fix(d, "w")
cmd = [sys.executable, ts.SUITE_PY, "run", "--item", "validate-placement,validate-netem"]
p = subprocess.Popen(cmd + fx.common(), env=fx.env(FAKE_VALIDATE_HANG="placement"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
pidfile = None
for _ in range(1200):  # a bound on the wait, not a verdict: the stand-in check says when it is waiting
    data = fx.data()
    if data and os.path.exists(os.path.join(data, "validate", "hung.pid")):
        pidfile = os.path.join(data, "validate", "hung.pid")
        break
    if p.poll() is not None:
        break
    time.sleep(0.05)
if pidfile is None:
    print("the stand-in check never waited:", p.communicate()[0][-300:])
    sys.exit(0)
with open(pidfile) as f:
    os.kill(int(f.read()), signal.SIGINT)
out, _ = p.communicate(timeout=120)
st = fx.state()["items"]
af = os.path.join(fx.data(), "items", "validate-placement", "attempts.json")
att = json.load(open(af)) if os.path.exists(af) else {}
print("suite exit status after the command was interrupted: %d" % p.returncode)
print("validate-placement: %s, attempts recorded %s" % (st["validate-placement"]["outcome"], att.get("attempts", "none")))
print("validate-netem taken afterwards: %s" % ("validate-netem" in st))
PY
