#!/usr/bin/env python3
"""suite_cost.py: what a run of the suite costs besides its load window, and the bound of a pass that follows from it.

  suite_cost.py measure [--check] DIR...    per-run cost of the run folders under DIR (a suite data directory, its `runs/`, or any folder of runs): the wall time of
                                            a run less its load window, by kind of run, from the files the runner wrote (no process, no clock read: the modification times of
                                            `status.json` of the runs of a sweep folder, in the order they ended). `--check` fails when `[cost] run_overhead_s` or
                                            `calibration_overhead_s` of the manifest is below what was measured (the 90th percentile of the complete runs)
  suite_cost.py profile JOB...               the wall seconds of one quick take (`profile.py run JOB --smoke`, one take, short windows) of each job, into a scratch folder: what the manifest's `quick = { seconds = N }`
                                            of the job must be at least (the host's power state is not judged here: the time of the take is, not its numbers)
  suite_cost.py bound [--scale full|quick] [--jobs N] [--ready all] [--no-build]   (--jobs: default 1; at the quick scale the host's default, as `plan` takes it)
                                            the bound of a pass from the manifest (`plan` prints the same lines): per item its runs and seconds, the total, the bound
                                            with lanes; `--ready all` counts the items that need the owner's environment as run (the whole suite on a host where it is up)

Where the overhead goes (the runner, tools/bench/lib/runner.py): before the window, the reading of the neighbours (`--noise-seconds`, 0.5 s) and the start of the processes; after
it, the processes' drain and exit, the collectors' last read, the fingerprint and the building and checking of the run record, and the environment's checks again. The
first is a constant of the runner, the rest grows with the size of the record (the series of the run), so a short window costs the same as a long one: this is why a quick
pass is bounded by the number of its runs and not by its windows.
"""
import argparse
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import suite_budget, suite_manifest as sm, suite_schedule  # noqa: E402


def read(path):
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def sweep_folders(top):
    """The folders that hold run folders: a run folder has status.json and plan.json; its parent is the sweep folder."""
    found = set()
    for dp, _dn, fn in os.walk(top):
        if "status.json" in fn and "plan.json" in fn and "_calibration" not in dp.split(os.sep):
            found.add(os.path.dirname(dp))
    return sorted(found)


SETUP_S = 0.1   # what the runner does before it writes plan.json (the environment's checks, the CPU choice): the gap between two runs, 0.04 to 0.05 s at the median


def measure(tops):
    """[(group, window_s, overhead_s, processes)] of every complete run: its own span (`plan.json`, written when the run's work begins, to `status.json`, written when it
    ends) less its window, plus what comes before `plan.json`. Runs with a shim (the plan's tail) or a restart driver (the peer is down) are left out; a group is `plain`
    or `calibrated` (the run took a closed-loop run first: its span holds it)."""
    rows = []
    for top in tops:
        for sf in sweep_folders(top):
            for name in os.listdir(sf):
                d = os.path.join(sf, name)
                st, plan = read(os.path.join(d, "status.json")), read(os.path.join(d, "plan.json"))
                if st is None or plan is None or st["state"] != "complete":
                    continue
                kinds = {x["kind"] for x in plan.get("drivers", [])}
                if "restart" in kinds or any(x["name"] == "shim" for x in plan.get("processes", [])):
                    continue
                span = os.stat(os.path.join(d, "status.json")).st_mtime - os.stat(os.path.join(d, "plan.json")).st_mtime
                rows.append(("calibrated" if "calibrate" in kinds else "plain", plan["duration_s"], span + SETUP_S - plan["duration_s"], len(plan.get("processes", []))))
    return rows


def pct(values, p):
    v = sorted(values)
    return v[min(len(v) - 1, int(p * len(v)))]


def cmd_measure(a):
    rows = measure(a.dirs)
    if not rows:
        print("suite_cost: no run folder with a complete predecessor under %s" % ", ".join(a.dirs), file=sys.stderr)
        return 2
    m = sm.load()
    status = 0
    plain = [r[2] for r in rows if r[0] == "plain"]
    cal = [(r[1], r[2]) for r in rows if r[0] == "calibrated"]
    by_n = {}
    for r in rows:
        if r[0] == "plain":
            by_n.setdefault(r[3], []).append(r[2])
    for n in sorted(by_n):
        print("plain runs of %2d processes: %5d runs, beyond the window median %.2f s, 90th percentile %.2f s, largest %.2f s;  manifest bound %.2f s%s" % (
            n, len(by_n[n]), statistics.median(by_n[n]), pct(by_n[n], 0.9), max(by_n[n]), suite_budget.run_overhead(m, n),
            "" if suite_budget.run_overhead(m, n) >= pct(by_n[n], 0.9) else "  BELOW the 90th percentile"))
        if a.check and suite_budget.run_overhead(m, n) < pct(by_n[n], 0.9) and len(by_n[n]) >= 5:
            status = 1
    report = [] if by_n else [("plain", "run_overhead_s", plain)]
    if cal:   # a calibrated run that did its calibration (the first run of a point and variant) is longer than its window by more than a plain run is
        plain_med = statistics.median(plain or [m.cost["run_overhead_s"]])
        report.append(("calibrated", "calibration_overhead_s", [o - w - plain_med for w, o in cal if o > w + 2 * plain_med]))
    for group, key, over in report:
        if not over:
            continue
        p90 = pct(over, 0.9)
        windows = sorted({r[1] for r in rows if r[0] == group})
        print("%-10s %5d runs (windows %s s): beyond the window median %.2f s, 90th percentile %.2f s, largest %.2f s;  manifest %s = %g s%s" % (
            group, len(over), ", ".join("%g" % w for w in windows), statistics.median(over), p90, max(over), key, m.cost[key],
            "" if m.cost[key] >= p90 else "  BELOW the 90th percentile"))
        if a.check and m.cost[key] < p90:
            status = 1
    return status


def cmd_bound(a):
    m = sm.load()
    state = {"ready": {n: True for s in m.root_steps for n in [s["id"]]} if a.ready == "all" else {}, "ac": True, "profile": "performance", "governor": "performance"}
    state["ready"].update({"perf": True})
    items = [i for i in m.items if sm.item_status(m, i, state, "full", None, (), (), a.scale)[0] == sm.RAN]
    per, total = suite_budget.sequential(m, items, None, a.scale)
    print("%-40s %6s %10s" % ("item", "runs", "seconds"))
    for i in items:
        s, n = per[i["id"]]
        print("%-40s %6d %10.0f" % (i["id"], n, s or 0))
    pool, reserved = suite_schedule.host_cores() if a.scale == "quick" or (a.jobs or 1) > 1 else (None, None)
    jobs = a.jobs if a.jobs is not None else (suite_schedule.default_jobs(pool) if a.scale == "quick" else 1)   # the quick scale's default, as `plan` takes it
    for line in suite_budget.lines(m, items, None, a.scale, jobs, pool, reserved, not a.no_build):
        print(line)
    return 0


def cmd_profile(a):
    import shutil
    import subprocess
    import tempfile
    import time
    m = sm.load()
    status = 0
    for job in a.jobs:
        out = tempfile.mkdtemp(prefix="suite_cost_profile_")
        t0 = time.monotonic()
        r = subprocess.run([sys.executable, os.path.join(HERE, "..", "profile", "profile.py"), "run", job, "--smoke", "--ignore-power", "--out", os.path.join(out, "job"), "--force"],
                           capture_output=True, text=True)
        took = time.monotonic() - t0
        shutil.rmtree(out, ignore_errors=True)
        item = next((i for i in m.items if i["kind"] == "profile" and i["job"] == job), None)
        have = item.get("quick", {}).get("seconds") if item else None
        print("%-32s exit %d, %5.1f s;  manifest quick seconds %s%s" % (job, r.returncode, took, have, "" if have is None or have >= took else "  BELOW"))
        if r.returncode != 0 or (a.check and have is not None and have < took):
            status = 1
    return status


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    sub = ap.add_subparsers(dest="cmd", required=True)
    me = sub.add_parser("measure")
    me.add_argument("dirs", nargs="+")
    me.add_argument("--check", action="store_true")
    pr = sub.add_parser("profile")
    pr.add_argument("jobs", nargs="+")
    pr.add_argument("--check", action="store_true")
    bo = sub.add_parser("bound")
    bo.add_argument("--scale", choices=sm.SCALES, default="full")
    bo.add_argument("--jobs", type=int, default=None)
    bo.add_argument("--ready", choices=("none", "all"), default="none")
    bo.add_argument("--no-build", action="store_true", help="the programs are given: an item that runs the original does not build it, so it may run in a lane")
    a = ap.parse_args(argv)
    return {"measure": cmd_measure, "profile": cmd_profile, "bound": cmd_bound}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
