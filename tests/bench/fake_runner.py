#!/usr/bin/env python3
"""A stand-in for tools/bench/run.py in the suite's self-test: the same arguments, run folders of the same names (it plans with the runner's own
code), but no process and no measurement: each run it takes is a folder with status.json (complete) and bench.json. What it does is set by the
environment, so that a test can stage what the suite must handle:

  FAKE_RUNNER_LOG        every invocation is appended here (sweep, runs dir, number of runs taken)
  FAKE_REFUSE            comma list of sweeps whose `--dry-run --read-back` says `would be REFUSED`
  FAKE_FAIL              comma list of sweeps that exit 1 without taking a run
  FAKE_KILL_AT           kill the parent (the suite) with SIGKILL at the Nth invocation that takes runs, before taking any (a kill halfway)
  FAKE_HANG_AT           at the Nth invocation that takes runs: write the file $FAKE_RUNNER_LOG.hung and sleep (until the suite ends it)
  FAKE_FLAG_ONCE         a sweep whose first taken run carries the flag FAKE_FLAG (default noisy_neighbour) in the first invocation only
  FAKE_FLAG_ALWAYS       likewise in every invocation (a run that is flagged again after its retake)
  FAKE_POWER_CHANGE      a sweep whose first taken run reports a mains-power reason the preflight did not read (a power-state change), once
"""
import json
import os
import signal
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import run as run_tool  # noqa: E402
from lib import runner  # noqa: E402


def counter(path):
    n = 0
    try:
        n = int(open(path).read())
    except (OSError, ValueError):
        pass
    open(path, "w").write(str(n + 1))
    return n + 1


def main():
    a = run_tool.parser().parse_args(sys.argv[1:])
    name = a.sweeps[0]
    s = run_tool.load_sweep(name)
    r = runner.Runner(a, s)
    r.apply_quick()
    runs = r.runs()
    state = os.environ["FAKE_RUNNER_LOG"] + ".state"
    if a.dry_run:
        if name in os.environ.get("FAKE_REFUSE", "").split(","):
            print("[1/1] x\n  would be REFUSED: needs owner environment (fake): the namespaces are absent")
        else:
            print("[1/1] x\n  read-back: every check holds")
        return 0
    taken = []
    if name in os.environ.get("FAKE_FAIL", "").split(","):
        with open(os.environ["FAKE_RUNNER_LOG"], "a") as f:
            f.write("%s %s FAILED\n" % (name, a.runs_dir))
        return 1
    todo = [x for x in runs if not os.path.exists(os.path.join(r.sweep_dir, r.rid(x), "status.json"))
            or json.load(open(os.path.join(r.sweep_dir, r.rid(x), "status.json")))["state"] != "complete"]
    if todo and os.environ.get("FAKE_KILL_AT") and counter(state + ".kill") == int(os.environ["FAKE_KILL_AT"]):
        os.kill(os.getppid(), signal.SIGKILL)
        return 9
    if todo and os.environ.get("FAKE_HANG_AT") and counter(state + ".hang") == int(os.environ["FAKE_HANG_AT"]):
        open(os.environ["FAKE_RUNNER_LOG"] + ".hung", "w").close()
        import time
        time.sleep(600)
    first = True
    once_done = os.path.exists(state + ".once." + name)
    for run in todo:
        rid = r.rid(run)
        d = os.path.join(r.sweep_dir, rid)
        os.makedirs(d, exist_ok=True)
        flags, reasons = [], []
        if first and name == os.environ.get("FAKE_FLAG_ONCE") and not once_done:
            flags.append({"flag": os.environ.get("FAKE_FLAG", "noisy_neighbour"), "category": "environment", "detail": "staged"})
            open(state + ".once." + name, "w").close()
        if first and name == os.environ.get("FAKE_FLAG_ALWAYS"):
            flags.append({"flag": "noisy_neighbour", "category": "environment", "detail": "staged"})
        if first and name == os.environ.get("FAKE_POWER_CHANGE") and not os.path.exists(state + ".power." + name):
            reasons.append("mains power offline (on battery)")
            open(state + ".power." + name, "w").close()
        first = False
        with open(os.path.join(d, "bench.json"), "w") as f:
            json.dump({"run_id": rid, "sweep": name, "flags": flags, "orientation_reasons": reasons, "orientation_only": bool(reasons), "eligible": not flags}, f)
        with open(os.path.join(d, "status.json"), "w") as f:
            json.dump({"state": "complete", "reason": "", "runner_pid": os.getpid()}, f)
        taken.append(rid)
    with open(os.environ["FAKE_RUNNER_LOG"], "a") as f:
        f.write("%s %s %d\n" % (name, a.runs_dir, len(taken)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
