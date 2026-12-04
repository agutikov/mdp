"""The profile selection rule of the manifest (`[rule.profile_selection]`): which points of the run's own data get an `auto-` profile job.

For each sweep of the rule, the point of the variant under test with the least CPU headroom (the largest share of its busiest thread, as
tools/bench/scaling.py reads a thread's utilization: CPU seconds over the seconds the collector watched it, median over the point's runs) is
profiled when no fixed job of tools/profile/configs.toml already profiles that point. The job is `auto-<sweep>-<value>`, one take, the full job.
A sweep whose runs cannot be read (no record, no collector, no run) leaves the fixed list alone and is named in the notes.
"""
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
import scaling  # noqa: E402
from lib import aggregate as ag, runner, suite_data  # noqa: E402


def busiest_points(runs_dir, sweep, variant):
    """{value key: (share, value)} of the points of `variant` in runs_dir/sweep: the median over runs of the busiest thread's utilization, per power state
    the points are kept apart as the scaling tables keep them."""
    pts = {}
    base = os.path.join(runs_dir, sweep)
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not scaling.read(run) or b["variant"] != variant:
            continue
        try:
            with open(os.path.join(base, run["folder"], "run.json")) as f:
                rec = json.load(f)
            threads, _, _ = scaling.utilizations(rec)
        except (OSError, ValueError, KeyError):
            continue
        if not threads:
            continue
        key = (ag.value_key(b["value"]), scaling.state_of(rec))
        pts.setdefault(key, {"value": b["value"], "shares": []})["shares"].append(max(u for u, _ in threads))
    return {k: (statistics.median(p["shares"]), p["value"]) for k, p in pts.items()}


def job_name(sweep, value):
    return "auto-%s-%s" % (sweep, suite_data.slug(value))


def select(runs_dir, rule, fixed_configs, variant="unoptimized"):
    """(items, notes): the auto profile items to add and what the rule said about each sweep. `fixed_configs` is configs.toml as a dict."""
    items, notes = [], []
    for sweep in rule.get("sweeps", []):
        if not os.path.isdir(os.path.join(runs_dir, sweep)):
            notes.append("%s: no runs in this directory: no auto job" % sweep)
            continue
        try:
            pts = busiest_points(runs_dir, sweep, variant)
        except Exception as e:  # the runs of a sweep are the data of other stages' readers: a damaged one is said, not fatal
            notes.append("%s: the runs cannot be read (%s): no auto job" % (sweep, e))
            continue
        if not pts:
            notes.append("%s: no run of %s with a thread utilization to read: no auto job" % (sweep, variant))
            continue
        (share, value) = max(pts.values(), key=lambda t: (t[0], str(t[1])))
        fixed = [n for n, c in sorted(fixed_configs.items())
                 if c["sweep"] == sweep and c["variant"] == variant and not c.get("pinned") and not c.get("config") and not c.get("requester_flags")
                 and runner.value_matches(str(c["value"]), value)]
        if fixed:
            notes.append("%s: the least headroom is at %s (busiest thread %.2f): profiled by the fixed job %s" % (sweep, value, share, fixed[0]))
            continue
        name = job_name(sweep, value)
        notes.append("%s: the least headroom is at %s (busiest thread %.2f): job %s" % (sweep, value, share, name))
        items.append({"id": "profile-" + name, "group": "profile", "kind": "profile", "job": name, "name": name, "takes": 1, "needs": ["perf"],
                      "stages": ["S8"], "sections": ["profiles"], "auto": True,
                      "config": {"sweep": sweep, "variant": variant, "value": str(value),
                                 "what": "selected by the data of this run: the point of %s with the least CPU headroom (busiest thread %.2f)" % (sweep, share)}})
    return items, notes


def configs_toml(items):
    """The text of the `--configs` file of profile.py for the auto items."""
    out = ["# the profile jobs the suite's data selected (profile.py run NAME --configs THIS FILE)", ""]
    for i in items:
        c = i["config"]
        out += ["[%s]" % i["job"], 'sweep = "%s"' % c["sweep"], 'variant = "%s"' % c["variant"], 'value = "%s"' % c["value"],
                'what = "%s"' % c["what"].replace('"', "'"), 'findings = ["S8"]', ""]
    return "\n".join(out)
