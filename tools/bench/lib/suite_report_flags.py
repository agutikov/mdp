"""The drift guard and the anomaly detectors of the report (`suite_report.py drift START END`, `suite_report.py flags RUNS`).

Rules (printed in the output; a flag is a line with the row id and the evidence, and whether a flag is a finding is a human step):

  drift     the framed-TCP reference point (`msgsize_iops`, `tcp_framed`) taken at the start of the suite and again at its end: per value, the median
            of the counted runs at the end over the median at the start, against the noise bound of the point's class (the measured bound of the
            directory, else the sweep's own spread limit). Beyond the bound the machine drifted; within it did not drift beyond the bound.
  bimodal   a point of 4 or more counted repeats whose sorted values split, at the largest gap, into two clusters of at least two repeats each, the gap
            between them above the bound of the class (in the median of the point) and each cluster inside the bound itself (repeats in two places:
            not scattered).
  spread    a point whose spread (range over median) of its counted repeats is above the bound of its class, and which is not bimodal.
  left out  every run that is not in a median: excluded (a flag or a failed verdict: the reasons), not run (refused, failed, incomplete), damaged;
            the runs of the data directory's `flagged` list (still flagged after the retake) and `aside/` (set aside, taken again) are named too.
  build     a point whose runs are of a build (commit) other than the one most of its sweep's counted runs are of.
"""
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
from lib import aggregate as ag, noisebound as nz, render  # noqa: E402

MIN_BIMODAL = 4
MIN_SIDE = 2


def load_noise(path):
    if path and os.path.exists(path):
        try:
            return nz.load(path)
        except nz.NoiseError:
            return None
    return None


def class_bound(noise, klass, sweep):
    """(percent, what) of a class: the measured bound, else the sweep's own spread limit."""
    if noise is not None and klass in noise.classes:
        return noise.classes[klass], "measured, class %s" % klass
    return render.sweep_info(sweep)[2], "the sweep's spread limit (no measured noise bound)"


def point_bound(noise, sweep, klass, variant, value_text):
    """(percent, what) of one point: its listed bound when larger than the class's."""
    pct, what = class_bound(noise, klass, sweep)
    if noise is not None:
        p = noise.points.get((sweep, variant, value_text))
        if p is not None and p > pct:
            return p, "point %s/%s" % (variant, value_text)
    return pct, what


def sweeps_in(runs_dir):
    if not os.path.isdir(runs_dir):
        return []
    return sorted(n for n in os.listdir(runs_dir) if not n.startswith("_") and n != "profiles" and os.path.isdir(os.path.join(runs_dir, n)))


def klass_param(runs):
    kl = sorted({r["bench"]["class"] for r in runs if r["bench"]})
    pa = sorted({r["bench"]["parameter"] for r in runs if r["bench"]})
    return (kl[0] if kl else None), (pa[0] if pa else "value")


def counted_values(point, primary):
    return [r["metrics"][primary] for r in point["used"] if r["metrics"] and r["metrics"].get(primary) is not None]


def bimodal(values, bound_percent):
    """(low cluster, high cluster) when the values split in two tight clusters further apart than the bound, else None."""
    v = sorted(values)
    if len(v) < MIN_BIMODAL:
        return None
    med = statistics.median(v)
    if med == 0:
        return None
    gaps = [(v[i] - v[i - 1], i) for i in range(1, len(v))]
    gap, at = max(gaps)
    low, high = v[:at], v[at:]
    if len(low) < MIN_SIDE or len(high) < MIN_SIDE:
        return None
    inside = lambda c: (max(c) - min(c)) / med * 100 <= bound_percent  # noqa: E731
    if gap / med * 100 > bound_percent and inside(low) and inside(high):
        return low, high
    return None


# ------------------------------------------------------------------------------------------------------------------------ drift

def reference_medians(take_dir, sweep, variant, orientation):
    """{value text: (median, runs counted)} of one variant of one sweep in a take directory, or None when the directory has no such sweep."""
    if not os.path.isdir(os.path.join(take_dir, sweep)):
        return None
    runs = ag.read_sweep(take_dir, sweep, orientation)
    klass, param = klass_param(runs)
    if klass is None:
        return {}
    primary = ag.PRIMARY[klass]
    out = {}
    for p in ag.aggregate(runs).values():
        if p["variant"] != variant:
            continue
        vals = counted_values(p, primary)
        if vals:
            out[ag.value_text(param, p["value"])] = (statistics.median(vals), len(vals))
    return out


def drift_report(start, end, noise_file=None, orientation=True, sweep="msgsize_iops", variant="tcp_framed"):
    noise = load_noise(noise_file)
    a = reference_medians(start, sweep, variant, orientation)
    b = reference_medians(end, sweep, variant, orientation)
    lines = ["# Drift guard", "",
             "Rule: the reference point (`%s`, variant `%s`) taken at the start of the suite and again at its end: per value, the median of the counted runs at the end over the "
             "median at the start, against the noise bound of the point's class (%s). Beyond the bound: the machine drifted; within it: did not drift beyond the bound. "
             "Command: `python3 tools/bench/lib/suite_report.py drift <DATA>/drift/start <DATA>/drift/end`." % (sweep, variant, "the measured bound of the directory" if noise else
                                                                                                                  "the sweep's own spread limit: no measured noise bound in this directory"), ""]
    if a is None or b is None:
        lines.append("Not taken: %s." % ("neither the start nor the end point" if a is None and b is None else ("the start point" if a is None else "the end point")))
        lines.append("No drift verdict: the drift guard needs both points (the items `drift-start` and `drift-end`).")
        return "\n".join(lines) + "\n", None
    klass = "iops"
    pct, what = class_bound(noise, klass, sweep)
    lines += ["| value | start median | end median | end over start | bound | verdict |", "| --- | --- | --- | --- | --- | --- |"]
    drifted = []
    common = sorted(set(a) & set(b), key=lambda t: t)
    for v in sorted(common, key=lambda t: (len(t), t)):
        (ma, na), (mb, nb) = a[v], b[v]
        d = (mb / ma - 1) * 100 if ma else float("nan")
        bound, bwhat = point_bound(noise, sweep, klass, variant, v)
        over = abs(d) > bound
        if over:
            drifted.append(v)
        lines.append("| %s | %.6g (%d runs) | %.6g (%d runs) | %+.1f %% | %.0f %% (%s) | %s |" % (v, ma, na, mb, nb, d, bound, bwhat, "the machine drifted" if over else "did not drift beyond the bound"))
    only = sorted(set(a) ^ set(b))
    for v in only:
        lines.append("| %s | %s | %s | - | - | not compared (a point with no counted run on one side) |" % (v, "%.6g" % a[v][0] if v in a else "none", "%.6g" % b[v][0] if v in b else "none"))
    lines.append("")
    if not common:
        lines.append("Verdict: no common point with counted runs: not compared.")
        return "\n".join(lines) + "\n", None
    lines.append("Verdict: %s." % ("the machine drifted at %s" % ", ".join(drifted) if drifted else "the machine did not drift beyond the bound (%.0f %%, %s)" % (pct, what)))
    return "\n".join(lines) + "\n", bool(drifted)


# ------------------------------------------------------------------------------------------------------------------------ flags

def flags_report(runs_dir, noise_file=None, orientation=True, data_dir=None, sweeps=None):
    noise = load_noise(noise_file)
    names = [s for s in sweeps_in(runs_dir) if not sweeps or s in sweeps]
    lines = ["# Anomaly flags and the runs left out", "",
             "Rules: **bimodal**: a point of %d or more counted repeats whose sorted values split, at the largest gap, into two clusters of at least %d repeats each, further apart "
             "than the bound of the class (in the point's median) and each inside the bound itself (repeats in two places, not scattered). **spread**: the spread (range over median) of the "
             "counted repeats above the bound of the class, the point not bimodal. **left out**: every run that is in no median, with the reason the report gives. **build**: a point "
             "whose runs are of another build than most of the sweep's. The bound is %s. A flag is a line with the row id (`sweep/variant/value`) and the evidence; whether it is a finding "
             "is a human step (the register). Command: `python3 tools/bench/lib/suite_report.py flags <DATA>/runs`." % (
                 MIN_BIMODAL, MIN_SIDE, "the measured noise bound of the directory (a point listed there with its own bound uses it)" if noise else
                 "the sweep's own spread limit (no measured noise bound in this directory)"), ""]
    bim, spr, left, bld, counts = [], [], [], [], []
    for sweep in names:
        runs = ag.read_sweep(runs_dir, sweep, orientation)
        if not runs:
            continue
        klass, param = klass_param(runs)
        pts = ag.aggregate(runs)
        kinds = {k: sum(1 for r in runs if r["kind"] == k) for k in ("used", "excluded", "not run", "damaged")}
        counts.append((sweep, len(runs), kinds))
        for r in runs:
            if r["kind"] in ("excluded", "not run", "damaged"):
                b = r["bench"] or {}
                row = "%s/%s/%s" % (sweep, b.get("variant", "?"), ag.value_text(b.get("parameter", "value"), b.get("value")) if b else "?")
                left.append("* `%s` run `%s`: %s: %s" % (row, r["folder"], r["kind"], "; ".join(r["reasons"]) or "no reason recorded"))
        if klass is None:
            continue
        primary = ag.PRIMARY[klass]
        commits_all = {}
        for p in pts.values():
            for r in p["used"]:
                commits_all[(r["commit"] or "?")[:12]] = commits_all.get((r["commit"] or "?")[:12], 0) + 1
        main = max(sorted(commits_all), key=lambda c: commits_all[c]) if commits_all else None
        for p in ag.ordered(pts):
            vt = ag.value_text(param, p["value"])
            row = "%s/%s/%s" % (sweep, p["variant"], vt)
            vals = counted_values(p, primary)
            if len(vals) >= 3:
                bound, what = point_bound(noise, sweep, klass, p["variant"], vt)
                med = statistics.median(vals)
                sp = (max(vals) - min(vals)) / med * 100 if med else 0.0
                bm = bimodal(vals, bound)
                if bm:
                    bim.append("* `%s`: bimodal: %d repeats in two clusters, %d around %.6g and %d around %.6g (gap %.1f %% of the median, bound %.0f %%, %s)" % (
                        row, len(vals), len(bm[0]), statistics.median(bm[0]), len(bm[1]), statistics.median(bm[1]), (min(bm[1]) - max(bm[0])) / med * 100, bound, what))
                elif sp > bound:
                    spr.append("* `%s`: spread %.1f %% over %d repeats (range %.6g .. %.6g, median %.6g), above the bound of %.0f %% (%s)" % (row, sp, len(vals), min(vals), max(vals), med, bound, what))
            if main is not None:
                other = sorted({(r["commit"] or "?")[:12] for r in p["used"]} - {main})
                if other:
                    bld.append("* `%s`: runs of build %s; most of the sweep's counted runs are of %s" % (row, ", ".join(other), main))
    lines.append("## Runs by sweep")
    lines.append("")
    lines += ["| sweep | run folders | used | excluded | not run | damaged |", "| --- | --- | --- | --- | --- | --- |"]
    for sweep, n, k in counts:
        lines.append("| %s | %d | %d | %d | %d | %d |" % (sweep, n, k["used"], k["excluded"], k["not run"], k["damaged"]))
    if not counts:
        lines.append("| (no run folder) | | | | | |")
    lines.append("")
    for title, rows, empty in (("Bimodal points", bim, "no point is bimodal"), ("Spread above the bound", spr, "no point has a spread above its bound"),
                               ("Points of another build", bld, "every counted run of a sweep is of one build"), ("Runs left out of the numbers", left, "no run is left out")):
        lines.append("## %s" % title)
        lines.append("")
        lines += rows if rows else ["None: %s." % empty]
        lines.append("")
    still, aside = suite_state_lists(data_dir)
    lines.append("## Runs the suite set aside or could not clear of their flag")
    lines.append("")
    if data_dir is None:
        lines.append("Not read (no data directory).")
    else:
        lines += ["* still flagged after the retake, left out: %s" % s for s in still] or ["None still flagged after the retake."]
        lines += ["* set aside and taken again (`aside/`): %s" % s for s in aside] or ["None set aside."]
    return "\n".join(lines) + "\n", {"bimodal": len(bim), "spread": len(spr), "left_out": len(left), "build": len(bld)}


def suite_state_lists(data_dir):
    if not data_dir:
        return [], []
    try:
        with open(os.path.join(data_dir, "suite.json")) as f:
            doc = json.load(f)
    except (OSError, ValueError):
        return [], []
    still, aside = [], []
    for ident, st in sorted(doc.get("items", {}).items()):
        for fl in st.get("flagged", []) or []:
            still.append("item `%s`: `%s/%s` (%s)" % (ident, fl["sweep"], fl["run"], ", ".join(fl["flags"])))
        for a in st.get("aside", []) or []:
            aside.append("item `%s`: `%s/%s` (%s) -> `%s`" % (ident, a["sweep"], a["run"], ", ".join(a["flags"]), a["to"]))
    return still, aside
