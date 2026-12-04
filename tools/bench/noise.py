#!/usr/bin/env python3
"""noise.py TAKE_DIR [TAKE_DIR ...] [--confirm DIR ...] [--out FILE --state TEXT --source TEXT] [--check]: the noise bound of repeated runs.

A TAKE_DIR is a runs folder (as tools/bench/run.py writes: one folder per sweep) of ONE invocation of the sweeps; more than one are
the same sweeps taken again, the first is the reference take (--sweeps restricts it to the sweeps the later takes repeat). The runs that count are those the report counts (aggregate.py, the
orientation labels let in; the variants with no median in the reports, the original and iperf2, are not in it). Method, per class
(reqresp, iops, bulk), for the primary metric of the class:

  spread of a point   (largest - smallest) / median of its repeats in one take (the statistic of the sweeps' own `[spread]`); a point
                      of 3 or more counted repeats
  drift of a point    |median in a later take / median in the first take - 1|: what the same point gives when it is taken again
  CV of a point       sample standard deviation / mean of the repeats of one take (recorded, not the bound)
  class bound         the larger of the nearest-rank 95th percentiles of the class's spreads (every take) and drifts, rounded up to a
                      whole percent. Two medians of the same point differ by less than it unless the point is one that does not follow
                      its class: it is the smallest difference between two medians that the reports call a difference
  noisier points      a point whose spread or drift is above the class bound is listed with its own bound (the largest of them, rounded up);
                      --point adds one that a by-name check gave (marked `given`): the larger of the two bounds counts
  confirmation        --confirm takes do not enter the bound: every point they share with the first take has a drift, all are to be within
                      the bound of the point (class or own), and the count and every exception are recorded

Nothing is written without --out; with --check the file is derived again and compared, byte for byte, with --out (the runs are
git-ignored, so the gate holds the derivation by tests/bench/test_noise.py on synthetic runs).
"""
import argparse
import json
import math
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import aggregate as ag  # noqa: E402
from lib import noisebound as nz  # noqa: E402

MIN_REPEATS = 3
PERCENTILE = 95


def key_of(sweep, p, param):
    return (sweep, p["variant"], ag.value_text(param, p["value"]))


def read_take(runs_dir, only=None):
    """{(sweep, variant, value text): {"class", "primary", "values": [rate of each counted run], "median", "spread", "cv"}};
    `only`: the sweeps to read (a take directory that holds more than the sweeps the bound is for)."""
    out = {}
    for sweep in sorted(n for n in os.listdir(runs_dir) if not n.startswith("_") and os.path.isdir(os.path.join(runs_dir, n)) and (only is None or n in only)):
        runs = ag.read_sweep(runs_dir, sweep, True)
        klasses = {r["bench"]["class"] for r in runs if r["bench"]}
        params = {r["bench"]["parameter"] for r in runs if r["bench"]}
        if len(klasses) != 1 or len(params) != 1:
            continue
        klass, param = klasses.pop(), params.pop()
        primary = ag.PRIMARY[klass]
        for p in ag.aggregate(runs).values():
            vals = [r["metrics"][primary] for r in p["used"] if r["metrics"].get(primary) is not None]
            if len(vals) < MIN_REPEATS:
                continue
            med = statistics.median(vals)
            if med == 0:
                continue
            out[key_of(sweep, p, param)] = {"class": klass, "values": vals, "median": med, "spread": (max(vals) - min(vals)) / med,
                                            "cv": statistics.stdev(vals) / statistics.mean(vals)}
    return out


def nearest_rank(values, pct):
    v = sorted(values)
    return v[max(1, math.ceil(pct / 100 * len(v))) - 1]


def up(x_percent):
    """Rounded up to a whole percent (a float error of the division does not cost a percent)."""
    return float(math.ceil(round(x_percent, 6)))


def drifts_of(takes):
    """{key: [|median in take k / median in the first take - 1| in percent, k = 2 ...]}: what an invocation later gives."""
    out = {}
    for t in takes[1:]:
        for key, v in t.items():
            if key in takes[0]:
                out.setdefault(key, []).append(100 * abs(v["median"] / takes[0][key]["median"] - 1))
    return out


def derive(takes, confirm, state, source, given=()):
    """The document of noise.json: the bound from `takes` (a list of read_take results), checked on `confirm` (the same)."""
    drifts = drifts_of(takes)
    classes = {}
    for k in nz.CLASSES:
        sp = [100 * v["spread"] for t in takes for v in t.values() if v["class"] == k]
        cv = [100 * v["cv"] for t in takes for v in t.values() if v["class"] == k]
        dr = [d for key, ds in drifts.items() if takes[0][key]["class"] == k for d in ds]
        if not sp:
            raise SystemExit("noise.py: no point of class %s has %d counted repeats in the takes" % (k, MIN_REPEATS))
        classes[k] = {"bound_percent": up(max(nearest_rank(sp, PERCENTILE), nearest_rank(dr, PERCENTILE) if dr else 0)), "points": len(sp),
                      "spread_p95_percent": round(nearest_rank(sp, PERCENTILE), 2), "spread_median_percent": round(statistics.median(sp), 2),
                      "spread_max_percent": round(max(sp), 2), "drifts": len(dr),
                      "drift_p95_percent": round(nearest_rank(dr, PERCENTILE), 2) if dr else None,
                      "drift_max_percent": round(max(dr), 2) if dr else None,
                      "cv_median_percent": round(statistics.median(cv), 2), "cv_max_percent": round(max(cv), 2)}
    noisy = {}
    for t in takes:
        for key, v in t.items():
            if 100 * v["spread"] > classes[v["class"]]["bound_percent"]:
                noisy[key] = max(noisy.get(key, 0), 100 * v["spread"])
    for key, ds in drifts.items():
        if max(ds) > classes[takes[0][key]["class"]]["bound_percent"]:
            noisy[key] = max(noisy.get(key, 0), max(ds))
    points = []
    for key in sorted(noisy):
        points.append({"sweep": key[0], "variant": key[1], "value": key[2], "bound_percent": up(noisy[key]),
                       "spread_percent": [round(100 * t[key]["spread"], 2) for t in takes if key in t],
                       "drift_percent": [round(d, 2) for d in drifts.get(key, [])],
                       "note": "spread or drift above its class's bound in a take"})
    for g in given:  # a point whose bound a by-name check gave (not derived here): the larger of it and the derived one
        key = (g["sweep"], g["variant"], g["value"])
        mine = [p for p in points if (p["sweep"], p["variant"], p["value"]) == key]
        if mine:
            mine[0]["bound_percent"] = max(mine[0]["bound_percent"], g["bound_percent"])
            mine[0]["note"] += "; " + g["note"]
        else:
            points.append(dict(g, note=g["note"]))
    points.sort(key=lambda p: (p["sweep"], p["variant"], p["value"]))
    own_bound = {(p["sweep"], p["variant"], p["value"]): p["bound_percent"] for p in points}
    pairs = within = 0
    exceeding = []
    for ct in confirm:
        for key, v in sorted(ct.items()):
            if key not in takes[0]:
                continue
            d = 100 * abs(v["median"] / takes[0][key]["median"] - 1)
            bound = own_bound.get(key, classes[v["class"]]["bound_percent"])
            pairs += 1
            if round(d, 6) <= bound:
                within += 1
            else:
                exceeding.append({"sweep": key[0], "variant": key[1], "value": key[2], "difference_percent": round(d, 2), "bound_percent": bound})
    doc = {
        "schema": nz.SCHEMA,
        "state": state,
        "source": source,
        "method": ("Spread of a point = (largest - smallest) / median of its repeats in one take (at least %d counted repeats); drift of a "
                   "point = the absolute difference of its median in a later take from its median in the first, over the first. Class bound = "
                   "the larger of the nearest-rank %dth percentiles of the class's spreads (every take) and drifts, rounded up to a whole percent; "
                   "a point whose spread or drift is above it is listed with its own bound (the largest of them, rounded up). Two medians of one "
                   "point differ by less than the bound unless the point is listed: that is the smallest difference the reports call a "
                   "difference. The confirmation compares the medians of takes that did not enter the bound with the first take's. "
                   "See tools/bench/noise.py." % (MIN_REPEATS, PERCENTILE)),
        "classes": classes,
        "points": points,
        "confirmation": {"takes": len(confirm), "pairs": pairs, "within_bound": within, "exceeding": exceeding},
    }
    nz.Noise(doc, "derived")  # the document reads back
    return doc


def text_of(doc):
    return json.dumps(doc, indent=1, sort_keys=True) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("takes", nargs="+", help="runs folders: the takes the bound is derived from, the first is the reference take")
    ap.add_argument("--sweeps", metavar="A,B", help="the first (reference) take is restricted to these sweeps: the suite's own runs of the four reference "
                    "sweeps sit in a directory with every other sweep, whose spreads (the loss rows') must not enter the bound")
    ap.add_argument("--confirm", action="append", default=[], metavar="DIR", help="a take that is not in the bound: its medians are held to it (repeatable)")
    ap.add_argument("--point", action="append", default=[], metavar="SWEEP:VARIANT:VALUE:PERCENT:NOTE",
                    help="a noisier point that a by-name check gave (its bound is not derived here; NOTE names the check); repeatable")
    ap.add_argument("--out", help="write here (default: print)")
    ap.add_argument("--state", default="", help="the host state of the takes, as the runs record it (required with --out)")
    ap.add_argument("--source", default="", help="the command that takes it again (required with --out)")
    ap.add_argument("--check", action="store_true", help="compare the derived file with --out, write nothing")
    a = ap.parse_args(argv)
    for d in a.takes + a.confirm:
        if not os.path.isdir(d):
            print("noise.py: %s is not a directory" % d, file=sys.stderr)
            return 2
    if (a.out or a.check) and not (a.state and a.source):
        print("noise.py: --state and --source are required with --out and --check", file=sys.stderr)
        return 2
    given = []
    for text in a.point:
        parts = text.split(":", 4)
        try:
            given.append({"sweep": parts[0], "variant": parts[1], "value": parts[2], "bound_percent": up(float(parts[3])), "note": parts[4], "given": True})
        except (IndexError, ValueError):
            print("noise.py: --point wants SWEEP:VARIANT:VALUE:PERCENT:NOTE, not %r" % text, file=sys.stderr)
            return 2
    only = set(x for x in a.sweeps.split(",") if x) if a.sweeps else None
    doc = derive([read_take(d, only if k == 0 else None) for k, d in enumerate(a.takes)], [read_take(d) for d in a.confirm], a.state or "(not given)", a.source or "(not given)", given)
    text = text_of(doc)
    if a.check:
        try:
            with open(a.out) as f:
                same = f.read() == text
        except OSError:
            same = False
        print("noise: %s" % ("ok" if same else "differs"))
        return 0 if same else 1
    if a.out:
        with open(a.out, "w") as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
