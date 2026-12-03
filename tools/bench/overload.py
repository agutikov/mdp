#!/usr/bin/env python3
"""overload.py RUNS_DIR SWEEP... [--variants A,B] [--fairness]: per point of an offered-load sweep, what the load did, as Markdown on standard output.

A point is a variant and a value of the sweep's varied parameter. A run is read when it is complete and its only flags are the power state and
a collector that could not take its stability figure; a run whose verdicts failed is read too (an overload is where a verdict may fail) and the
failed verdicts are listed per point. Every figure is the median of the read runs' own value, taken from the run records under RUNS_DIR and
nothing else:

  offered           the rate the plan asked for, messages per second, over the load sources: for the library the calibrated closed-loop rate of one
                    source (`bench.reference_messages_per_s`; the runner's calibration) times the source's own percentage (`rate_spec`, 150 for
                    overload); for a baseline its `rate_spec` in messages per second, for iperf2 its bit rate over the message size
  achieved          the primary rate (completed requests per second in the window); over offered
  corr p50/p99/p99.9/max   measured from the INTENDED send time (the schedule's, so a request that waited in the sender's queue counts its wait),
                    milliseconds; the histogram's buckets (steps of about 12 %), `max` is exact. Request/response: to the response; one-way: to the
                    library's confirmation (the one-way time itself is not corrected: it is stamped at the actual send); `-` for a baseline (it records none)
  send p50/p99/p99.9/max   from the actual send time (what a closed loop would report). Request/response: the round trip; one-way: the receiver's
                    one-way time by the sender's stamp (every variant but iperf2), milliseconds
  lag max ms        the largest delay of the sender behind its schedule (`schedule_lag_max_us`)
  late sends        sends made after their intended time (`late_sends`), and queue-full retries of the sender (`send_queue_full_retries`)
  rx_queue_full     datagrams or messages the library refused at its receive queue (`rx_queue_full`, every library process; `-` for a baseline)
  timed out         requests that timed out at the load source (`requests_timed_out`)
  pending peak      most messages waiting in the load source's library send queue (`pending_transmissions`, verdict series, about every 50 ms) and
                    `-` for a baseline
  rss peak / end MiB  the largest and the last resident size of the load source and of the responder, from the same series
  drain s           time from the end of generation until everything was answered (`drain_s`); `drained` is `drain_completed` of the runs

For a sweep that varies `offered_load` the table ends with the knee of each variant's curve: the first point where the achieved rate is below
0.97 of the offered or the corrected p99 is above 3 times that of the lowest load (a baseline has no corrected figure: its knee is the achieved rate's).

With `--fairness` instead: per point, over the runs' load sources (`req1` .. `reqN`), the jain index of the sources' own rates
\\(J = (\\sum x_i)^2 / (n \\sum x_i^2)\\) (1 is equal, 1/n is one source takes all), of the responder's per-source verified counts (the whole run) and the
smallest and largest source's share of the mean.

    python3 tools/bench/overload.py runs reqresp_offered_load --variants unoptimized
    python3 tools/bench/overload.py runs reqresp_fairness_overload --fairness
"""
import argparse
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import aggregate as ag  # noqa: E402

TOLERATED = ("power_state", "collector_missing")
MIB = 1048576.0


def read(run):
    if run["state"] != "complete" or run["metrics"] is None or run["bench"] is None:
        return False
    return not any(f["flag"] not in TOLERATED for f in run["bench"]["flags"])


def load_record(run_dir):
    with open(os.path.join(run_dir, "run.json")) as f:
        return json.load(f)


def jain(xs):
    xs = [float(x) for x in xs]
    if not xs or not any(xs):
        return None
    return sum(xs) ** 2 / (len(xs) * sum(x * x for x in xs))


def sources_of(record):
    """The load sources: the plan's processes named req, req1 .. reqN."""
    out = [p["summary"] for p in record["peers"] if p["name"].startswith("req")]
    return out or [p["summary"] for p in record["peers"] if p["summary"].get("role") == "sender"]  # iperf2: one pair, its sender


def series_peak(peer, key):
    s = (peer.get("verdicts") or {}).get("evidence", {}).get("series") or []
    v = [x[key] for x in s if isinstance(x.get(key), (int, float))]
    return (max(v), v[-1]) if v else (None, None)


def figures(record):
    out = {}
    srcs = sources_of(record)
    peers = {p["name"]: p for p in record["peers"]}
    b = record["bench"]
    n = len(srcs)
    ref = b.get("reference_messages_per_s")
    spec = srcs[0].get("rate_spec", "")  # the percentage the plan gave every source ("150%"), whichever parameter the sweep varies
    if spec.endswith("%"):  # mdp_peer: a percentage of the calibrated rate of one source
        out["offered"] = ref * float(spec[:-1]) / 100.0 * n if ref else None
    elif spec.endswith("msg/s"):  # the baselines: the plan gave the rate in messages per second
        out["offered"] = float(spec[:-5]) * n
    elif spec.endswith("bps") and str(srcs[0].get("size_spec", "")).isdigit():  # iperf2: a bit rate of messages of the size
        out["offered"] = float(spec[:-3]) / 8 / int(srcs[0]["size_spec"]) * n
    else:
        out["offered"] = None
    out["achieved"] = sum(s["msgs_per_s"] for s in srcs)
    out["ratio"] = out["achieved"] / out["offered"] if out["offered"] else None
    reqresp = b.get("class") == "reqresp"
    recv = [p["summary"] for p in record["peers"] if p["summary"].get("role") == "receiver"]
    # corrected: from the intended send time (a request/response: to the response; one-way: to the library's confirmation, no baseline has one);
    # send: from the actual send time (a request/response: the round trip; one-way: the receiver's one-way time by the sender's stamp)
    kinds = (("c", srcs, "rtt_intended" if reqresp else "confirm_intended"), ("r", srcs if reqresp else recv, "rtt" if reqresp else "oneway"))
    for pre, group, base in kinds:
        for k, q in (("50", "p50"), ("99", "p99"), ("999", "p999"), ("max", "max")):
            x = [s["%s_us_%s" % (base, q)] for s in group if s.get(base + "_count", 0) > 0 and s.get("%s_us_%s" % (base, q)) is not None]
            out[pre + k] = max(x) / 1000.0 if x else None  # the worst source of the run
    out["lag"] = max(s.get("schedule_lag_max_us", 0) for s in srcs) / 1000.0
    out["late"] = sum(s.get("late_sends", 0) for s in srcs)
    out["qretry"] = sum(s.get("send_queue_full_retries", 0) for s in srcs)
    out["timed_out"] = sum(s.get("requests_timed_out", 0) for s in srcs)
    out["drain"] = max(s.get("drain_s", 0) for s in srcs)
    out["drained"] = all(s.get("drain_completed", False) for s in srcs)
    rxq = [p["summary"].get("stats", {}).get("counters", {}).get("rx_queue_full") for p in record["peers"]]
    out["rxq"] = sum(x for x in rxq if x is not None) if any(x is not None for x in rxq) else None
    names = [p["name"] for p in record["peers"] if p["name"].startswith("req")] or [p["name"] for p in record["peers"] if p["summary"].get("role") == "sender"]
    first = peers[names[0]]
    resp = next((p for p in record["peers"] if p["name"].startswith("resp")), None)
    pk, _ = series_peak(first, "pending_transmissions")
    out["pending"] = pk if record["bench"]["variant"] in ("unoptimized", "original") else None
    out["rss_req"] = tuple(None if x is None else x / MIB for x in series_peak(first, "rss_bytes"))
    out["rss_resp"] = tuple(None if x is None else x / MIB for x in series_peak(resp, "rss_bytes")) if resp else (None, None)
    failed = []
    for p in record["peers"]:
        for name, vv in ((p.get("verdicts") or {}).get("verdicts") or {}).items():
            if vv.get("status") == "fail":
                failed.append("%s/%s" % (p["name"], name))
    out["failed"] = failed
    srcc = (resp or {}).get("summary", {}).get("sources") or []
    out["per_source_rx"] = [s["received"] for s in srcc if s.get("received") is not None]
    out["per_source_rate"] = [s["msgs_per_s"] for s in srcs]
    return out


def med(v):
    v = [x for x in v if x is not None]
    return statistics.median(v) if v else None


def fmt(x, digits=4):
    return "-" if x is None else ("%." + str(digits) + "g") % x


def points(runs_dir, sweep, variants):
    base = os.path.join(runs_dir, sweep)
    pts = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not read(run):
            continue
        if variants and b["variant"] not in variants:
            continue
        key = (b["variant"], ag.value_key(b["value"]))
        p = pts.setdefault(key, {"variant": b["variant"], "value": b["value"], "param": b["parameter"], "figs": []})
        p["figs"].append(figures(load_record(os.path.join(base, run["folder"]))))
    return pts


def knee(rows, ratio=0.97, factor=3.0):
    """The first point of an offered-load curve, [(value, achieved / offered, corrected p99 or None)] in the order of the load, where the
    achieved rate is below `ratio` of the offered, or the corrected p99 is above `factor` times that of the first point: its value and why; None if there is none."""
    base = next((p99 for _v, _r, p99 in rows if p99), None)
    for value, r, p99 in rows:
        if r is not None and r < ratio:
            return value, "achieved %.2f of offered" % r
        if base and p99 and p99 > factor * base:
            return value, "corrected p99 %.3g ms, %.1f times that of the lowest load" % (p99, p99 / base)
    return None


def knees(pts):
    out = []
    for variant in sorted({p["variant"] for p in pts.values()}):
        rows = [(p["value"], med([x["ratio"] for x in p["figs"]]), med([x["c99"] for x in p["figs"]])) for k, p in sorted(pts.items(), key=lambda kv: (kv[0][1])) if p["variant"] == variant]
        order = {v: i for i, v in enumerate(sorted({r[0] for r in rows}, key=lambda v: (v == "overload", v if v != "overload" else 0)))}
        rows.sort(key=lambda r: order[r[0]])
        k = knee(rows)
        out.append("* `%s`: %s" % (variant, "no knee in the points taken" if k is None else "knee at %s (%s)" % (("offered load %s %%" % k[0]) if k[0] != "overload" else "overload", k[1])))
    return out


def table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep, variants)
    if not pts:
        return ["(no read run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    head = [first["param"], "variant", "runs", "offered /s", "achieved /s", "ach / off", "corr p50", "corr p99", "corr p99.9", "corr max", "send p50", "send p99", "send p99.9", "send max", "lag max ms",
            "late sends", "queue retries", "rx_queue_full", "timed out", "pending peak", "rss peak req / resp MiB", "rss end req / resp", "drain s", "drained",
            "verdicts failed (runs)"]
    out = ["### `%s` (varied `%s`)\n" % (sweep, first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[0])):
        p = pts[key]
        f = p["figs"]
        failed = {}
        for x in f:
            for name in x["failed"]:
                failed[name] = failed.get(name, 0) + 1
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], str(len(f)), fmt(med([x["offered"] for x in f]), 4), fmt(med([x["achieved"] for x in f]), 4),
                 fmt(med([x["ratio"] for x in f]), 3), fmt(med([x["c50"] for x in f]), 3), fmt(med([x["c99"] for x in f]), 3), fmt(med([x["c999"] for x in f]), 3),
                 fmt(med([x["cmax"] for x in f]), 3),
                 fmt(med([x["r50"] for x in f]), 3), fmt(med([x["r99"] for x in f]), 3), fmt(med([x["r999"] for x in f]), 3), fmt(med([x["rmax"] for x in f]), 3), fmt(med([x["lag"] for x in f]), 3), fmt(med([x["late"] for x in f]), 4),
                 fmt(med([x["qretry"] for x in f]), 4), fmt(med([x["rxq"] for x in f]), 4), fmt(med([x["timed_out"] for x in f]), 4),
                 fmt(med([x["pending"] for x in f]), 4),
                 "%s / %s" % (fmt(med([x["rss_req"][0] for x in f]), 3), fmt(med([x["rss_resp"][0] for x in f]), 3)),
                 "%s / %s" % (fmt(med([x["rss_req"][1] for x in f]), 3), fmt(med([x["rss_resp"][1] for x in f]), 3)),
                 fmt(med([x["drain"] for x in f]), 3), "%d of %d" % (sum(1 for x in f if x["drained"]), len(f)),
                 ", ".join("%s (%d)" % kv for kv in sorted(failed.items())) or "none"]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    if first["param"] == "offered_load":
        out += ["Knee: the first point where the achieved rate is below 0.97 of the offered or the corrected p99 is above 3 times that of the lowest load.", ""] + knees(pts) + [""]
    return out


def fairness_table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep, variants)
    if not pts:
        return ["(no read run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    head = [first["param"], "variant", "runs", "achieved /s", "jain of the sources' rates", "lowest run", "jain of the responder's counts", "smallest / mean", "largest / mean",
            "verdicts failed (runs)"]
    out = ["### `%s` (varied `%s`), per-source fairness\n" % (sweep, first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[0])):
        p = pts[key]
        f = p["figs"]
        jr = [jain(x["per_source_rate"]) for x in f]
        jc = [jain(x["per_source_rx"]) for x in f]
        lo = [min(x["per_source_rate"]) / statistics.mean(x["per_source_rate"]) for x in f if x["per_source_rate"] and statistics.mean(x["per_source_rate"]) > 0]
        hi = [max(x["per_source_rate"]) / statistics.mean(x["per_source_rate"]) for x in f if x["per_source_rate"] and statistics.mean(x["per_source_rate"]) > 0]
        failed = {}
        for x in f:
            for name in x["failed"]:
                failed[name] = failed.get(name, 0) + 1
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], str(len(f)), fmt(med([x["achieved"] for x in f]), 4), fmt(med(jr), 4),
                 fmt(min([j for j in jr if j is not None], default=None), 4), fmt(med(jc), 4), fmt(med(lo), 3), fmt(med(hi), 3),
                 ", ".join("%s (%d)" % kv for kv in sorted(failed.items())) or "none"]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants", help="comma list; default every variant of the runs")
    ap.add_argument("--fairness", action="store_true", help="the per-source fairness table instead")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("overload.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join((fairness_table if a.fairness else table)(a.runs_dir, s, variants)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
