"""The schedule of a parallel collection (`--jobs N`, only with `--scale quick` or `--profile smoke`): lanes, what runs alone, what waits for what.

The rules, each from the code it relies on (plans/m0-poc/p4-baseline/suite-design.md section 11 has the worked example):

* A **lane** is a set of CPUs of its own. The runner (and `profile.py`) choose the CPUs of a run from the CPUs their own process may use (`os.sched_getaffinity`),
  so an item started under `taskset -c LANE` is confined to its lane without a change of either tool. The lanes are dealt from the host's physical cores in
  the order `hostenv.choose_cpus` prefers them (performance cores first), one core (all its hardware threads) never in two lanes, the core of CPU 0 (interrupts,
  the suite itself) in none.
* An item needs `budget + 1` cores of a lane (its CPU budget and one CPU for the runner, as `choose_cpus` gives it); an item whose budget is `unrestricted` needs all.
  An item that needs more than its lane has **runs in the lane anyway**, its processes sharing the lane's CPUs (`overcommit`: the runner records the flag `cpu_overcommit`):
  the quick scale is not a measurement, it asks that every item runs and leaves a valid record.
* **Alone** (nothing else runs while it does): the kinds that look at the whole host (`build`, `env`, `validate`, `probe`, `drift`), an item that needs a root step
  (the namespaces, the offloads, the socket buffers, a second host: shared host state), an item that builds the original. Everything else (`sweep`, `profile` with
  the capability `perf`) runs in a lane.
* **Order only where it matters.** An item that runs alone waits for every item before it and holds back every item after it; an item in a lane waits for the last
  alone item before it, for an earlier item of the same sweep (the same runs folder, or the same sweep taken again as a noise take: the reference take first) and,
  when it is a profile job, for every earlier sweep (the profile selection reads their data).
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
from lib import hostenv, runner, suite_manifest as sm  # noqa: E402

LANE_CORES = 5            # the cores of a lane in the default of a quick pass: the budget of the common sweep (4) and the runner's own
MAX_DEFAULT_LANES = 8
EVERYTHING = 1 << 30      # the need of an item that takes every core
LANE_KINDS = ("sweep", "profile")
KIND_REASON = {"build": "builds with every core", "env": "reads the whole host", "validate": "judges the whole host",
               "probe": "pins its own CPUs", "drift": "guard end: idle host"}
SHARED_NEEDS = ("second-host",)   # every need but `perf` changes or uses state the host shares (netns, offload, buffers, the second host)
NAMES = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"


class JobsError(Exception):
    pass


def host_cores(allowed=None):
    """([physical cores a lane may take], the core left out): each core is the tuple of its hardware threads that the runner may use, in the order `choose_cpus`
    prefers them (the performance cores of a hybrid processor first); the core of CPU 0 is left out."""
    allowed = set(allowed if allowed is not None else os.sched_getaffinity(0))
    ordered = []
    for cls in (hostenv.core_classes() or [allowed]):
        seen, groups = set(), []
        for c in sorted(cls & allowed):
            if c in seen:
                continue
            grp = tuple(x for x in hostenv.siblings(c) if x in allowed)
            seen.update(grp)
            groups.append(grp)
        groups.sort(key=lambda g: (0 in g, g[0]))
        ordered += groups
    left = next((g for g in ordered if 0 in g), None)
    return [g for g in ordered if g != left], left


def example_cores():
    """The canned host of the worked examples (the shape of a 24-core hybrid processor with 32 hardware threads: eight performance cores of two threads, CPUs 0 to 15,
    and sixteen efficiency cores of one, CPUs 16 to 31), in the form `host_cores` returns."""
    ordered = [(c, c + 1) for c in range(0, 16, 2)] + [(c,) for c in range(16, 32)]
    ordered.sort(key=lambda g: (g[0] >= 16, 0 in g, g[0]))
    return [g for g in ordered if 0 not in g], (0, 1)


# ------------------------------------------------------------------------------------------------------------------------ what an item needs

def budget_of(item):
    """The largest CPU budget of the item's runs (`EVERYTHING` for `unrestricted`), from the sweep files; None when it cannot be read."""
    if item["kind"] in ("sweep", "drift"):
        runs = []
        for entry in item["runs"]:
            got = sm.selected_runs(entry)
            if got is None:
                return None
            runs += got
    elif item["kind"] == "profile":
        cfg = item.get("config") or sm.profile_configs().get(item["job"])
        s = sm.sweep_of(cfg["sweep"]) if cfg else None
        if s is None or isinstance(s, Exception):
            return None
        runs = [r for r in sm.planner.expand(s) if r["repeat"] == 1 and r["variant"] == cfg["variant"] and runner.value_matches(str(cfg["value"]), list(r["vary"].values())[0])]
    else:
        return None
    if not runs:
        return None
    return max(EVERYTHING if r["cpu_budget"] == "unrestricted" else int(r["cpu_budget"]) for r in runs)


def need_of(item):
    """Cores of a lane the item needs: its budget and one for the runner; `EVERYTHING` when the budget is unrestricted or unknown."""
    b = budget_of(item)
    return EVERYTHING if b is None or b >= EVERYTHING else b + 1


def variants_of(item):
    if item["kind"] in ("sweep", "drift"):
        return {r["variant"] for e in item["runs"] for r in (sm.selected_runs(e) or [])}
    if item["kind"] == "profile":
        cfg = item.get("config") or sm.profile_configs().get(item["job"]) or {}
        return {cfg.get("variant")}
    return set()


def sweeps_of(item):
    return {e["sweep"] for e in item.get("runs", [])} if item["kind"] in ("sweep", "drift") else set()


def kind_reason(item, own_original_build=False):
    """Why an item runs alone whatever the lanes are, or None."""
    if item["kind"] not in LANE_KINDS:
        return KIND_REASON.get(item["kind"], "kind %s" % item["kind"])
    shared = [n for n in item.get("needs", []) if n != "perf"]
    if shared:
        return "needs %s: host state is shared" % ", ".join(shared)
    if own_original_build and "original" in variants_of(item):
        return "builds the original"
    return None


# ------------------------------------------------------------------------------------------------------------------------------- the lanes

def default_jobs(pool):
    """The number of lanes of a quick pass when `--jobs` is not given: one lane for each `LANE_CORES` cores a lane may take (a lane of that many holds the CPU budget
    of the most common sweep, 4, and the runner's core), at most `MAX_DEFAULT_LANES`; 1 (no parallelism) when the host has no room for two."""
    n = min(MAX_DEFAULT_LANES, len(pool) // LANE_CORES)
    return n if n >= 2 else 1


def make_lanes(pool, jobs):
    """(n, width, [cpu list per lane]): `jobs` lanes asked for, as many as the pool of cores holds (one core at least in a lane); a lane is `width` cores dealt
    round robin from the pool (so each lane has the same mix of core types)."""
    n = min(jobs, len(pool))
    if n < 1:
        return 0, 0, []
    width = len(pool) // n
    return n, width, [sorted(c for g in pool[s:n * width:n] for c in g) for s in range(n)]


def make(items, jobs, pool, reserved=None, own_original_build=False):
    """The schedule of the items that would run (in manifest order). A dict: jobs (asked), n (lanes), width, lanes, reserved, pool, and per item id
    `info[id] = {need, alone (reason or None), over (it needs more than a lane has), after (ids) or None for every earlier item}`, `overcommitted` (the ids of the items that
    run in a lane with fewer CPUs than their budget), `segments`, `refused` (why there is no parallelism, or None)."""
    needs = {i["id"]: need_of(i) for i in items}
    reasons = {i["id"]: kind_reason(i, own_original_build) for i in items}
    n, width, lanes = make_lanes(pool, jobs)
    out = {"jobs": jobs, "n": n, "width": width, "lanes": lanes, "reserved": reserved, "pool": len(pool), "info": {}, "refused": None}
    if n < 2:
        out["refused"] = ("--jobs %d: this host has %d cores for lanes (the core of CPU 0 left out): room for %d lane, no parallelism" % (jobs, len(pool), n))
    alone = dict(reasons)
    deps = dependencies(items, alone)
    for i in items:
        out["info"][i["id"]] = {"need": needs[i["id"]], "alone": alone[i["id"]], "over": not alone[i["id"]] and needs[i["id"]] > width, "after": deps[i["id"]]}
    out["overcommitted"] = [i["id"] for i in items if out["info"][i["id"]]["over"]]
    out["segments"] = segments(items, alone, deps, n)
    return out


def dependencies(items, alone):
    """{id: ids it waits for, or None when it waits for every item before it}. `alone` maps an id to why it runs alone (None: it runs in a lane)."""
    deps, last_alone, since = {}, None, []
    for i in items:
        ident = i["id"]
        if alone[ident]:
            deps[ident] = None
            last_alone, since = ident, []
            continue
        d = [last_alone] if last_alone else []
        for j in since:
            if sweeps_of(i) & sweeps_of(j) or (i["kind"] == "profile" and j["kind"] in ("sweep", "drift")):
                d.append(j["id"])
        deps[ident] = d
        since.append(i)
    return deps


def waits_text(item, deps, alone):
    """The `after` column of the plan for one item: the last alone item before it, the items of the same sweep, `every sweep before it` for a profile job."""
    d = deps[item["id"]]
    if d is None:
        return "every item before it"
    head = [d[0]] if d and alone.get(d[0]) else []
    rest = d[len(head):]
    if item["kind"] == "profile":
        return ", ".join(head + ["every sweep before it"])
    return ", ".join(head + rest) or "-"


def segments(items, alone, deps, n):
    """[(first id, last id, items, longest chain, rounds)] of the stretches of items between two alone items: `rounds` is the least number of rounds of up to n
    items at once (`ceil(items / n)`, and no fewer than the longest chain of waits)."""
    out, cur = [], []
    for i in items + [None]:
        if i is not None and not alone[i["id"]]:
            cur.append(i)
            continue
        if cur:
            level = {}
            for j in cur:
                level[j["id"]] = 1 + max([level.get(x, 0) for x in deps[j["id"]]] or [0])
            chain = max(level.values())
            out.append((cur[0]["id"], cur[-1]["id"], len(cur), chain, max(chain, math.ceil(len(cur) / max(n, 1)))))
            cur = []
    return out


def lane_name(k):
    return NAMES[k] if k < len(NAMES) else str(k + 1)


def foot_lines(sched):
    """The lines under the plan's table for a parallel schedule."""
    if sched["refused"]:
        return [sched["refused"]]
    n = sched["n"]
    lines = ["jobs %d%s: %d lanes of %d cores each (%d of the %d cores a lane may take; the core of CPUs %s is left out: interrupts and the suite itself)" % (
        n, "" if n == sched["jobs"] else " (asked %d; capped to the %d cores the pool holds)" % (sched["jobs"], n),
        n, sched["width"], n * sched["width"], sched["pool"], ",".join(str(c) for c in sched["reserved"]) if sched["reserved"] else "-")]
    for k, cpus in enumerate(sched["lanes"]):
        lines.append("  lane %s  CPUs %s" % (lane_name(k), hostenv.format_cpulist(cpus)))
    if sched.get("overcommitted"):
        w = sched["overcommitted"]
        lines.append("%d items need more than the %d cores of a lane and run in a lane anyway, their processes sharing its CPUs (%s%s; the runs are flagged cpu_overcommit: the quick scale is not a measurement)" % (
            len(w), sched["width"], ", ".join(w[:3]), ", ..." if len(w) > 3 else ""))
    alone = [i for i, v in sched["info"].items() if v["alone"]]
    lines.append("%d items run alone (each waits for every item before it and holds back every item after it), %d in a lane" % (len(alone), len(sched["info"]) - len(alone)))
    for a, b, count, chain, rounds in sched["segments"]:
        lines.append("  stretch %s .. %s: %d items, longest chain of waits %d, at least %d round%s of up to %d" % (a, b, count, chain, rounds, "" if rounds == 1 else "s", n))
    return lines
