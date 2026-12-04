#!/usr/bin/env python3
"""scaling.py RUNS_DIR SWEEP... [--variants A,B] [--state]: per point of a scalability sweep, how the rate, its sharing and the CPU scale, as Markdown on standard output.

A point is a variant at a value of the sweep's varied parameter (peers, topology or cores) **in one power state**: the profile and the governor
the runs' fingerprints record are part of the point, so runs taken under different profiles are never pooled in one row (they are two rows, and
the first column says which). A run is read when it is complete and its only flags are the power state and a collector that could not take its
stability figure; a run whose verdicts failed is read too and the failed verdicts are listed per point. Every figure is the median over the
read runs of the run's own value, taken from the run records under RUNS_DIR and nothing else:

  achieved          the sum of the load sources' own rates (messages per second; the report's primary metric), and the spread over the runs
                    (range over median)
  per source        the mean rate of one source; `jain` the index \\(J = (\\sum x_i)^2 / (n \\sum x_i^2)\\) of the sources' own rates (1 is equal,
                    1/n is one source takes all; the lowest run in brackets), and the smallest and largest source over the mean
  cpu ns / msg      the CPU of every process (user plus system, whole run) over the requests (request/response) or messages the sources sent
                    (`extras.py` computes it, so the tables agree)
  utilization       of a thread: its CPU seconds over the seconds the collector watched it (`collectors.process.threads`), 1 is one hardware thread
                    busy all the time. Of the budget: the CPU of all processes over (the CPUs the run was pinned to times the longest observation).
                    The library's threads are `mdp-recv` and `mdp-send`; the peer's own (verifying, sampling) threads are the others; a baseline
                    has one thread
  first saturated   the resource with the highest utilization, among the budget and every thread of every process, **if it is at or above
                    0.85** ("saturated"); otherwise "none" and the highest is named, which is then a rate held down by something that is not CPU
                    (a sleep, a window, a queue); the second highest is named too

With `--state` instead (library runs): the peer table and the confirmation state of the responder(s): the peers it lists at the end and at most,
the confirmations it holds waiting (`pending_confirmations`, from the verdict series, every 50 ms), the resident size, the confirmation datagrams
sent per message, the receive-queue refusals, the datagrams the kernel dropped on the sockets and the peers evicted.

    python3 tools/bench/scaling.py runs reqresp_incast
    python3 tools/bench/scaling.py runs reqresp_incast --variants unoptimized --state
"""
import argparse
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extras  # noqa: E402
import overload  # noqa: E402
from lib import aggregate as ag  # noqa: E402

TOLERATED = ("power_state", "collector_missing")
SATURATED = 0.85
MIB = 1048576.0
LIBRARY_THREADS = ("mdp-recv", "mdp-send")


def read(run):
    if run["state"] != "complete" or run["metrics"] is None or run["bench"] is None:
        return False
    return not any(f["flag"] not in TOLERATED for f in run["bench"]["flags"])


def state_of(record):
    """(profile, governor) of the run, as its fingerprint recorded them."""
    fp = record.get("fingerprint") or {}
    prof = (fp.get("power") or {}).get("platform_profile", "unknown")
    ac = (fp.get("power") or {}).get("ac_online")
    gov = (fp.get("cpu") or {}).get("governor") or {}
    govs = "/".join(sorted(gov)) if isinstance(gov, dict) and gov else "unknown"
    return "profile=%s, governor=%s%s" % (prof, govs, "" if ac else ", NOT on mains")


def sources_of(record):
    return overload.sources_of(record)


def utilizations(record):
    """[(utilization, "process/thread")] of every thread of every process; the budget's own is returned apart: (utilization, cpus)."""
    out = []
    cpu_total = 0.0
    obs = 0.0
    for p in record["peers"]:
        if p["name"] == "xfer":
            continue
        proc = (p.get("collectors") or {}).get("process") or {}
        if not proc.get("available"):
            continue
        o = proc.get("observed_s") or 0.0
        obs = max(obs, o)
        cpu_total += proc.get("cpu_s") or 0.0
        for t in proc.get("threads") or []:
            if o > 0:
                out.append((t["cpu_s"] / o, "%s/%s" % (p["name"], t["name"])))
    b = record["bench"]
    cpus = b.get("cpu_budget") or (record.get("fingerprint") or {}).get("cpu", {}).get("logical_cpus") or 1
    budget = cpu_total / (obs * cpus) if obs > 0 else None
    return out, budget, cpus


def first_saturated(threads, budget):
    cand = list(threads)
    if budget is not None:
        cand.append((budget, "CPU budget"))
    cand.sort(key=lambda x: -x[0])
    top = cand[0] if cand else None
    second = cand[1] if len(cand) > 1 else None
    return top, second


def figures(record):
    srcs = sources_of(record)
    out = {"state": state_of(record)}
    out["achieved"] = sum(s["msgs_per_s"] for s in srcs)
    rates = [s["msgs_per_s"] for s in srcs]
    out["rates"] = rates
    out["per_source"] = statistics.mean(rates) if rates else None
    out["jain"] = overload.jain(rates)
    mean = statistics.mean(rates) if rates else 0
    out["lo"] = min(rates) / mean if mean > 0 else None
    out["hi"] = max(rates) / mean if mean > 0 else None
    ex = extras.figures(record, record["bench"]["class"], record["bench"]["variant"])
    out["cpu_ns"] = ex.get("cpu_ns")
    out["drops"] = ex.get("drops")
    out["conf_bytes"] = ex.get("conf_bytes")
    threads, budget, cpus = utilizations(record)
    out["budget"] = budget
    out["cpus"] = cpus
    top, second = first_saturated(threads, budget)
    out["top"] = top
    out["second"] = second
    lib = [u for u, n in threads if n.split("/", 1)[1] in LIBRARY_THREADS]
    out["lib_max"] = max(lib) if lib else None
    for key, thread in (("recv", "mdp-recv"), ("send", "mdp-send")):
        v = [u for u, n in threads if n.endswith("/" + thread)]
        out[key] = max(v) if v else None
    # the table of the responder(s)
    resps = [p for p in record["peers"] if p["name"].startswith("resp")] or [p for p in record["peers"] if p["summary"].get("role") == "receiver"]
    out["peers_end"] = sum(p["summary"].get("stats", {}).get("peer_count", 0) for p in resps) if resps else None
    pk = [overload.series_peak(p, "peers")[0] for p in resps]
    out["peers_peak"] = sum(x for x in pk if x is not None) if any(x is not None for x in pk) else None
    pc = [overload.series_peak(p, "pending_confirmations") for p in resps]
    out["pend_peak"] = sum(x[0] for x in pc if x[0] is not None) if any(x[0] is not None for x in pc) else None
    out["pend_end"] = sum(x[1] for x in pc if x[1] is not None) if any(x[1] is not None for x in pc) else None
    rss = [overload.series_peak(p, "rss_bytes")[0] for p in resps]
    out["rss"] = max(x for x in rss if x is not None) / MIB if any(x is not None for x in rss) else None
    allc = [p["summary"].get("stats", {}).get("counters") for p in record["peers"]]
    allc = [c for c in allc if isinstance(c, dict)]
    out["rxq"] = sum(c.get("rx_queue_full", 0) for c in allc) if allc else None
    out["evicted"] = sum(c.get("peers_evicted", 0) for c in allc) if allc else None
    rc = [p["summary"].get("stats", {}).get("counters") for p in resps]
    rc = [c for c in rc if isinstance(c, dict)]
    msgs = sum(c.get("messages_received", 0) for c in rc)
    out["conf_dgrams"] = sum(c.get("tx_confirmation_packets", 0) for c in rc) / msgs if rc and msgs else None
    failed = []
    for p in record["peers"]:
        for name, vv in ((p.get("verdicts") or {}).get("verdicts") or {}).items():
            if vv.get("status") == "fail":
                failed.append("%s/%s" % (p["name"], name))
    out["failed"] = failed
    return out


def med(v):
    v = [x for x in v if x is not None]
    return statistics.median(v) if v else None


def fmt(x, digits=4):
    return "-" if x is None else ("%." + str(digits) + "g") % x


def spread(v):
    v = [x for x in v if x is not None]
    m = statistics.median(v) if v else 0
    return (max(v) - min(v)) / m if m else None


def points(runs_dir, sweep, variants):
    base = os.path.join(runs_dir, sweep)
    pts = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not read(run):
            continue
        if variants and b["variant"] not in variants:
            continue
        with open(os.path.join(base, run["folder"], "run.json")) as f:
            rec = json.load(f)
        fig = figures(rec)
        key = (b["variant"], ag.value_key(b["value"]), fig["state"])
        p = pts.setdefault(key, {"variant": b["variant"], "value": b["value"], "param": b["parameter"], "state": fig["state"], "figs": []})
        p["figs"].append(fig)
    return pts


def order(pts):
    vals = {}
    for k, p in pts.items():
        vals.setdefault(p["value"], len(vals))
    return sorted(pts, key=lambda k: (pts[k]["state"], pts[k]["variant"], _vkey(pts[k]["value"])))


def _vkey(v):
    if isinstance(v, (int, float)):
        return (0, v, "")
    s = str(v)
    return (1, 0, s) if not s.replace(".", "").isdigit() else (0, float(s), "")


def failed_text(f):
    failed = {}
    for x in f:
        for name in x["failed"]:
            failed[name] = failed.get(name, 0) + 1
    return ", ".join("%s (%d)" % kv for kv in sorted(failed.items())) or "none"


def saturation_text(f):
    tops = [x["top"] for x in f if x["top"]]
    if not tops:
        return "-", "-"
    u = med([t[0] for t in tops])
    names = sorted({t[1] for t in tops})
    # the resource named by most runs
    by = {}
    for t in tops:
        by[t[1]] = by.get(t[1], 0) + 1
    name = max(by, key=lambda k: (by[k], k))
    sec = [x["second"] for x in f if x["second"]]
    sname = "-"
    if sec:
        bs = {}
        for t in sec:
            bs[t[1]] = bs.get(t[1], 0) + 1
        sname = "%s %.2f" % (max(bs, key=lambda k: (bs[k], k)), med([t[0] for t in sec]))
    verdict = ("saturated: %s %.2f" % (name, u)) if u >= SATURATED else ("none (highest: %s %.2f)" % (name, u))
    if len(names) > 1:
        verdict += " [%d of %d runs name it]" % (by[name], len(tops))
    return verdict, sname


def table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep, variants)
    if not pts:
        return ["(no read run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    head = [first["param"], "variant", "state", "runs", "achieved /s (spread)", "per source /s", "jain (lowest)", "smallest / largest over mean", "cpu ns / msg", "budget util (CPUs)",
            "library recv / send thread util", "first saturated", "second", "verdicts failed (runs)"]
    out = ["### `%s` (varied `%s`)\n" % (sweep, first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in order(pts):
        p = pts[key]
        f = p["figs"]
        js = [x["jain"] for x in f if x["jain"] is not None]
        sat, sec = saturation_text(f)
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], p["state"], str(len(f)),
                 "%s (%s%%)" % (fmt(med([x["achieved"] for x in f]), 5), fmt(None if spread([x["achieved"] for x in f]) is None else 100 * spread([x["achieved"] for x in f]), 2)),
                 fmt(med([x["per_source"] for x in f]), 4), "%s (%s)" % (fmt(med(js), 4), fmt(min(js, default=None), 4)),
                 "%s / %s" % (fmt(med([x["lo"] for x in f]), 3), fmt(med([x["hi"] for x in f]), 3)), fmt(med([x["cpu_ns"] for x in f]), 5),
                 "%s (%s)" % (fmt(med([x["budget"] for x in f]), 2), fmt(med([x["cpus"] for x in f]), 3)),
                 "%s / %s" % (fmt(med([x["recv"] for x in f]), 2), fmt(med([x["send"] for x in f]), 2)), sat, sec, failed_text(f)]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def state_table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep, variants or {"unoptimized"})
    if not pts:
        return ["(no read run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    head = [first["param"], "variant", "state", "runs", "peers listed at the end / at most", "pending confirmations at most / at the end", "rss peak MiB", "confirmation datagrams / message",
            "confirmation bytes / msg", "rx_queue_full", "kernel drops / msg", "peers evicted"]
    out = ["### `%s` (varied `%s`), peer table and confirmation state of the responder(s)\n" % (sweep, first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in order(pts):
        p = pts[key]
        f = p["figs"]
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], p["state"], str(len(f)),
                 "%s / %s" % (fmt(med([x["peers_end"] for x in f]), 3), fmt(med([x["peers_peak"] for x in f]), 3)),
                 "%s / %s" % (fmt(med([x["pend_peak"] for x in f]), 5), fmt(med([x["pend_end"] for x in f]), 5)),
                 fmt(med([x["rss"] for x in f]), 3), fmt(med([x["conf_dgrams"] for x in f]), 3), fmt(med([x["conf_bytes"] for x in f]), 4), fmt(med([x["rxq"] for x in f]), 3),
                 fmt(med([x["drops"] for x in f]), 3), fmt(med([x["evicted"] for x in f]), 3)]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants", help="comma list; default every variant of the runs (the library only with --state)")
    ap.add_argument("--state", action="store_true", help="the peer table and confirmation state instead")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("scaling.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join((state_table if a.state else table)(a.runs_dir, s, variants)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
