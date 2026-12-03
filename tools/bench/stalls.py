#!/usr/bin/env python3
"""stalls.py RUNS_DIR SWEEP... [--variants A,B]: per point, how the request/response loop moves in time, from the runs' time series.

The series of a run (`series.csv`, one sample of the library's counters about every 100 ms) of the load source (the process that sends
the requests) gives the number of responses received at each sample. The window is the run's own: from the end of the warm-up to the end of the
generation (the run's `duration`, which includes the warm-up; the drain after it is left out). A sample whose interval brought no response is a
stalled sample (no request completed in that interval). Every figure is the median of the counted runs' own value (a run counts as in
`ceilings.py`):

  samples            samples in the window
  stalled share      stalled samples over samples, per cent
  longest stall ms   the longest run of consecutive stalled samples, in milliseconds of the series' own clock (a stall shorter than one
                     interval is not seen: the resolution is the sampling interval)
  lowest / median %  the lowest response rate of a sample (responses over the sample's own interval) over the median rate, per cent (a dip: 0 is a stalled sample)
  xfer GB/s          the transfer's goodput in the window (runs with a transfer: the receiver's verified bytes of the transfer's source, per second)
  xfer msgs          transfer messages the responder completed (verified) over the run

    python3 tools/bench/stalls.py runs reqresp_loss --variants unoptimized
    python3 tools/bench/stalls.py runs offered_load_iops --peer resp     # one-way messages: the responder's receipts per sample (a one-way sender receives none)
"""
import argparse
import csv
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ceilings  # noqa: E402
import extras  # noqa: E402
from lib import aggregate as ag  # noqa: E402


def load_series(run_dir, peer="req"):
    """[(t_ms, messages_sent, messages_received)] of the instance rows of process `peer` (the requester; for one-way messages the responder)."""
    out = []
    with open(os.path.join(run_dir, "series.csv"), newline="") as f:
        for r in csv.DictReader(f):
            if r["run_peer"] == peer and r["scope"] == "instance":
                out.append((int(r["t_ms"]), int(r["messages_sent"]), int(r["messages_received"])))
    return out


def window_stats(series, warm_ms, end_ms):
    """(samples, stalled share %, longest stall ms, lowest sample over the median, %) of [(t_ms, sent, received)] inside [warm_ms, end_ms], or Nones."""
    out = (None, None, None, None)
    if len(series) < 3:
        return out
    w = [x for x in series if warm_ms <= x[0] <= end_ms]
    if len(w) < 3:
        return out
    d = [(w[i][0] - w[i - 1][0], w[i][2] - w[i - 1][2]) for i in range(1, len(w))]
    longest = cur = 0
    for dt, n in d:
        cur = cur + dt if n <= 0 else 0
        longest = max(longest, cur)
    rates = sorted(n / dt for dt, n in d if dt > 0)
    med = statistics.median(rates)
    return (len(d), 100.0 * sum(1 for _dt, n in d if n <= 0) / len(d), longest, 100.0 * rates[0] / med if med > 0 else None)


def figures(run_dir, record, peer="req"):
    peers = {p["name"]: p["summary"] for p in record["peers"]}
    out = {}
    out["samples"], out["stalled"], out["longest"], out["dip"] = window_stats(load_series(run_dir, peer), int(record["bench"]["warmup_s"] * 1000), int(record["bench"]["duration_s"] * 1000))
    x = peers.get("xfer")
    out["xfer_gbs"] = None
    out["xfer_msgs"] = None
    if x is not None and x.get("tx_messages", 0) > 0:
        out["xfer_msgs"] = x["tx_confirmed"]
        out["xfer_gbs"] = x["msgs_per_s"] * (x["tx_payload_bytes"] / x["tx_messages"]) / 1e9
    return out


def fmt(x, digits=4):
    return "-" if x is None else ("%." + str(digits) + "g") % x


def med(v):
    v = [x for x in v if x is not None]
    return statistics.median(v) if v else None


def table(runs_dir, sweep, variants, peer="req"):
    base = os.path.join(runs_dir, sweep)
    pts = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not ceilings.counts(run):
            continue
        if variants and b["variant"] not in variants:
            continue
        key = (b["variant"], ag.value_key(b["value"]))
        p = pts.setdefault(key, {"variant": b["variant"], "value": b["value"], "param": b["parameter"], "figs": []})
        d = os.path.join(base, run["folder"])
        p["figs"].append(figures(d, extras.load(d), peer))
    if not pts:
        return ["(no counted run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    xfer = any(x["xfer_msgs"] is not None for p in pts.values() for x in p["figs"])
    head = [first["param"], "variant", "runs", "samples", "stalled share %", "longest stall ms", "lowest sample / median %"]
    if xfer:
        head += ["xfer GB/s", "xfer msgs"]
    out = ["### `%s` (varied `%s`)\n" % (sweep, first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[0])):
        p = pts[key]
        f = p["figs"]
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], str(len(f)), fmt(med([x["samples"] for x in f]), 4),
                 fmt(med([x["stalled"] for x in f]), 3), fmt(med([x["longest"] for x in f]), 4), fmt(med([x["dip"] for x in f]), 3)]
        if xfer:
            cells += [fmt(med([x["xfer_gbs"] for x in f]), 3), fmt(med([x["xfer_msgs"] for x in f]), 4)]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants", help="comma list; default every variant of the runs")
    ap.add_argument("--peer", default="req", help="the process whose series is read: req (default: the requester's responses) or resp (one-way messages: the responder's receipts)")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("stalls.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join(table(a.runs_dir, s, variants, a.peer)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
