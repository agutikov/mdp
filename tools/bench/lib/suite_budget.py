"""The upper bound of a pass of the suite, from the manifest and the constants of its `[cost]` table: no clock is read, so a gate test can hold it.

A pass is a list of items; each costs, at most:

* a sweep or drift item: for every run it starts, the run's load window (`duration_s`, the warm-up is inside it: `--warmup` leaves the first part of the generation out
  of the rates) plus its overhead (the part of a run that is not its window: the neighbour reading, the start of the processes, the drain, the collectors, the
  record, the environment's checks): `run_overhead_s` for a pair of processes and `process_overhead_s` for each more (a run with eight requesters starts nine);
  tools/bench/suite_cost.py measures both from the run folders; a run that offers a rate of the closed-loop maximum (driver `calibrate`)
  takes a closed-loop run of its point first (once for the repeats of a point and variant): the window plus `calibration_overhead_s`; a run with a shim lasts `plan.SHIM_TAIL_S` (30 s) beyond its window, a driver that restarts a peer adds
  the time the peer stays down and, for request/response, `restart_tail_s` (the requesters wait out what was in flight). At the quick scale the window is the runner's quick window and the runs are those of `quick_only`.
* `build`: `build_s` (the programs are built before; a first build is compile time and not in the bound); `env`: `capture_s`; a probe: its points, each 2 s of load, the
  linger it is given (default 12 s) and `probe_overhead_s`; a profile job: the `seconds` of its `quick` table at the quick scale (one take, short windows; `suite_cost.py profile JOB` takes it), else `profile_full_s` for the
  full take and `profile_short_s` for each short take.
* the validation checks have no bound here (they judge at their own windows and are off by default): a pass that takes them says so.

A run that does not end by itself costs more (the runner declares it stuck 60 s after its window and the suite takes it again once);
those are failures, not part of the bound, and `plan` says so. With `--jobs N` the items of a stretch between two alone items are bounded by the list-scheduling bound
`W / N + (1 - 1/N) x CP` (W the stretch's work, CP its longest chain of waits); the alone items add up.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
from lib import runner, suite_manifest as sm, suite_schedule  # noqa: E402
planner = sm.planner

PROBE_LOAD_S = 2.0   # eviction_probe.py: the requesters run 2 s
PROBE_LINGER_S = 12.0
PROBE_PEERS = (1, 8, 64)
COST_NOTE = "validation checks are not in the bound (off by default; they judge at their own windows)"


def run_overhead(m, processes):
    """The overhead of a run of `processes` processes beyond its window: `run_overhead_s` for the two of a pair, `process_overhead_s` for each more."""
    return m.cost["run_overhead_s"] + max(0, processes - 2) * m.cost["process_overhead_s"]


def window_of(run, scale):
    return runner.QUICK["duration_s"] if scale == "quick" else run["duration_s"]


def runs_of(item, variants=None, scale="full", smoke=False):
    """The planned runs of a sweep or drift item, as the suite takes them at `scale`."""
    out = []
    for r in item.get("runs", []):
        if smoke and item.get("smoke", {}).get("only") is not None:
            r = dict(r, only=item["smoke"]["only"])
        got = sm.selected_runs(sm.quick_entry(r) if scale == "quick" else r) or []
        out += [x for x in got if not variants or x["variant"] in variants]
    return out


def sweep_item_seconds(m, item, variants=None, scale="full"):
    """(seconds, runs): the bound of a sweep or drift item."""
    c = m.cost
    total, calibrated = 0.0, set()
    runs = runs_of(item, variants, scale)
    for run in runs:
        d = window_of(run, scale)
        total += d + run_overhead(m, len(run["processes"]))
        if any(pr["name"] == "shim" for pr in run["processes"]):   # the shim ends SHIM_TAIL_S after the window, and the run waits for it
            total += planner.SHIM_TAIL_S
        restarts = [x for x in run["drivers"] if x["kind"] == "restart"]
        if restarts:   # the peer stays down; then the requesters of a request/response run wait out what was in flight (measured: `restart_tail_s`)
            total += sum(x["down_s"] for x in restarts) + (c["restart_tail_s"] if run["params"]["pattern"] == "reqresp" else 0.0)
        if any(x["kind"] == "calibrate" for x in run["drivers"]):
            key = (run["sweep"], run["variant"], str(run["vary"]))
            if key not in calibrated:   # the calibration of a point and variant is kept for its repeats
                calibrated.add(key)
                total += d + c["calibration_overhead_s"]
    return total, len(runs)


def probe_seconds(m, item, scale="full"):
    cmd = sm.quick_command(item) if scale == "quick" else item["command"]
    text = " ".join(cmd)
    peers = re.search(r"--peers[ =]([\d,]+)", text)
    linger = re.search(r"--linger[ =]([\d.]+)", text)
    points = len(peers.group(1).split(",")) if peers else len(PROBE_PEERS)
    return points * (PROBE_LOAD_S + (float(linger.group(1)) if linger else PROBE_LINGER_S) + m.cost["probe_overhead_s"])


def profile_seconds(m, item, scale="full"):
    c = m.cost
    if scale == "quick" and "quick" in item:   # a job named with --item that is not in the quick selection is bounded as a full take
        return item["quick"]["seconds"]
    first = c["profile_short_s"] if item.get("short") else c["profile_full_s"]
    return first + (item["takes"] - 1) * c["profile_short_s"]


def item_seconds(m, item, variants=None, scale="full"):
    """(seconds, sweep runs) one item takes at most; None for an item that has no bound (a validation check)."""
    kind = item["kind"]
    if kind in ("sweep", "drift"):
        return sweep_item_seconds(m, item, variants, scale)
    if kind == "build":
        return m.cost["build_s"], 0
    if kind == "env":
        return m.cost["capture_s"], 0
    if kind == "probe":
        return probe_seconds(m, item, scale), 0
    if kind == "profile":
        return profile_seconds(m, item, scale), 0
    return None, 0


def sequential(m, items, variants=None, scale="full"):
    """{id: (seconds, runs)} of the items, and the total seconds (an item with no bound adds nothing)."""
    per = {i["id"]: item_seconds(m, i, variants, scale) for i in items}
    return per, sum(v[0] for v in per.values() if v[0] is not None)


def parallel(m, items, per, sched):
    """The bound of a pass with the lanes of `sched` (suite_schedule.make over the same items), or None when the host holds no lanes. The alone items add up; a stretch
    of lane items between two of them takes at most W/n + (1 - 1/n) x CP."""
    if sched["refused"]:
        return None
    n = sched["n"]
    total, stretch = 0.0, []

    def close():
        if not stretch:
            return 0.0
        ids = {i["id"] for i in stretch}
        work = sum(per[i["id"]][0] or 0.0 for i in stretch)
        longest = {}
        for i in stretch:
            before = [longest[x] for x in (sched["info"][i["id"]]["after"] or []) if x in ids]
            longest[i["id"]] = (per[i["id"]][0] or 0.0) + max(before or [0.0])
        return work / n + (1 - 1.0 / n) * max(longest.values())
    for i in items:
        if sched["info"][i["id"]]["alone"]:
            total += close() + (per[i["id"]][0] or 0.0)
            stretch = []
        else:
            stretch.append(i)
    return total + close()


def minutes(seconds):
    return "%.1f min" % (seconds / 60.0) if seconds < 7200 else "%.1f h" % (seconds / 3600.0)


def lines(m, running, variants, scale, jobs, pool, reserved, own_original_build):
    """The lines `plan` prints under its table: the bound of the pass (sequential, and with lanes: the `--jobs` of the plan, or at the quick scale what the default of this host
    would be), what it holds and what it leaves out, and, at the quick scale, the budget the bound of the plan is held to. `running` are the items that would run."""
    per, total = sequential(m, running, variants, scale)
    runs = sum(v[1] for v in per.values())
    kinds = {}
    for i in running:
        s = per[i["id"]][0]
        if s is not None:
            kinds[i["kind"]] = kinds.get(i["kind"], 0.0) + s
    parts = ", ".join("%s %s" % (k, minutes(v)) for k, v in sorted(kinds.items(), key=lambda kv: -kv[1]))
    out = ["upper bound of the pass, from the manifest's `[cost]` constants and the sweep files (no clock; `python3 tools/bench/suite_cost.py bound%s` re-takes it): "
           "sequential %s (%d sweep runs; %s)" % (" --scale quick" if scale == "quick" else "", minutes(total), runs, parts)]
    shown = jobs if jobs > 1 else (suite_schedule.default_jobs(pool) if pool and scale == "quick" else 1)
    par = None
    if pool and shown > 1:
        sched = suite_schedule.make(running, shown, pool, reserved, own_original_build)
        par = parallel(m, running, per, sched)
        out.append("  with --jobs %d%s: %s" % (shown, " (the default of the quick scale on this host)" if not jobs > 1 else "", sched["refused"] if par is None else minutes(par)))
    out.append("  not in the bound: %s; a run that does not end by itself (stuck 60 s after its window, then taken again once); an item that fails in a lane and is taken again alone; "
               "building the programs; the host being slower than the one `[cost]` was measured on" % COST_NOTE)
    if scale == "quick":
        budget = m.quick["budget_s"]
        bound = par if jobs > 1 and par is not None else total
        out.append("  budget of the quick scale: %s; the bound of this plan (%s) %s it" % (
            minutes(budget), "--jobs %d" % jobs if jobs > 1 else "--jobs 1: sequential", "fits" if bound <= budget else "EXCEEDS"))
    return out
