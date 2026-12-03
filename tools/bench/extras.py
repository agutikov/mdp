#!/usr/bin/env python3
"""extras.py RUNS_DIR SWEEP... [--variants A,B]: per point, the figures the report's tables do not carry, as Markdown on standard output.

A point is a variant and a value of the sweep's varied parameter; a run counts as in `ceilings.py` (its only flags are the power state
and a collector that could not take its stability figure, and no verdict failed). Every figure is the median of the counted runs' own
value, taken from the run records under RUNS_DIR and nothing else:

  req/s or msg/s     the primary rate (request/response: completed requests per second; one-way: messages per second)
  rtt p50/p99/p99.9  the load source's round trip percentiles, microseconds (request/response)
  cpu ns             user plus system time of every process, per request (request/response) or per message sent
  dgrams per unit    UDP datagrams the two processes sent (library or baseline counters) per request or per message sent, whole run
  conf B per unit    confirmation bytes the two processes sent (library counters) per request or per message sent, whole run
  retx               data datagrams the library sent again (both processes, whole run); at 0 % loss some are sent again because the
                     kernel dropped the first copy and some because the confirmation was late
  dup blocks         blocks the library received again (`blocks_duplicate`, both processes, whole run): the retransmissions whose
                     first copy had arrived (spurious, as the receiver counts them)
  retx share         the peer's `retransmitted_bytes_share` of the sender (library)
  drops per unit     datagrams the kernel dropped on the processes' sockets (collector `sockets.drops`, both processes) per request or message
  pkts/s tx          datagrams per second the load source sent in its window

Counters of the library cover the whole life of the process (warm-up and drain included), as do the sent requests they are divided by,
so a ratio is of the whole run. A figure a variant does not have is `-`: the baselines have no confirmations or retransmissions, and the framed TCP has no datagrams.

    python3 tools/bench/extras.py runs reqresp_outstanding_mtu1500 --variants unoptimized
"""
import argparse
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ceilings  # noqa: E402
from lib import aggregate as ag  # noqa: E402


def _num(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def load(run_dir):
    import json
    with open(os.path.join(run_dir, "run.json")) as f:
        return json.load(f)


def figures(record, klass, variant):
    """{name: number or None} for one run record."""
    peers = [p for p in record["peers"] if p["name"] != "xfer"]
    sums = [p["summary"] for p in peers]
    loads = [s for s in sums if s["role"] in ("sender", "both", "requester") and s["msgs_per_s"] > 0]
    if not loads:
        loads = [s for s in sums if s["msgs_per_s"] > 0]
    out = {}
    out["rate"] = sum(s["msgs_per_s"] for s in loads)
    if klass == "reqresp":
        for name, key in (("rtt_p50", "rtt_us_p50"), ("rtt_p99", "rtt_us_p99"), ("rtt_p999", "rtt_us_p999")):
            v = [s[key] for s in loads if s.get("rtt_count", 0) > 0]
            out[name] = max(v) if v else None
        units = sum(s["requests_sent"] for s in sums)
    else:
        units = sum(s["tx_messages"] for s in loads)
    cpu = sum(s["cpu_user_s"] + s["cpu_system_s"] for s in sums)
    out["cpu_ns"] = cpu * 1e9 / units if units > 0 and cpu > 0 else None
    counters = []
    for s in sums:
        st = s.get("stats")
        counters.append(st.get("counters") if isinstance(st, dict) else None)
    have = all(isinstance(c, dict) for c in counters)
    library = have and all(x.get("tool") == "mdp_peer" for x in sums)
    out["dgrams"] = None
    out["conf_bytes"] = None
    out["retx"] = None
    out["dup"] = None
    if have and units > 0 and (library or variant == "udp_mmsg"):
        out["dgrams"] = sum(c["tx_packets"] for c in counters) / units
    if library and units > 0:
        out["conf_bytes"] = sum(c["tx_confirmation_bytes"] for c in counters) / units
        out["retx"] = sum(c["retransmissions_data"] for c in counters)
        out["dup"] = sum(c["blocks_duplicate"] for c in counters)
    shares = [s["retransmitted_bytes_share"] for s in loads if _num(s.get("retransmitted_bytes_share"))]
    out["retx_share"] = max(shares) if shares and library else None
    drops = 0
    seen = False
    for p in peers:
        sk = (p.get("collectors") or {}).get("sockets")
        if isinstance(sk, dict) and sk.get("available") and _num(sk.get("drops")):
            drops += sk["drops"]
            seen = True
    out["drops"] = drops / units if seen and units > 0 else None
    pk = [s["tx_packets_per_s"] for s in loads if _num(s.get("tx_packets_per_s"))]
    out["pps_tx"] = sum(pk) if pk else None
    return out


def med(values):
    v = [x for x in values if x is not None]
    return statistics.median(v) if v else None


def fmt(x, digits=4):
    if x is None:
        return "-"
    return ("%." + str(digits) + "g") % x


def table(runs_dir, sweep, variants):
    base = os.path.join(runs_dir, sweep)
    pts = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not ceilings.counts(run):
            continue
        if variants and b["variant"] not in variants:
            continue
        key = (b["variant"], ag.value_key(b["value"]))
        p = pts.setdefault(key, {"variant": b["variant"], "value": b["value"], "param": b["parameter"], "klass": b["class"], "figs": []})
        p["figs"].append(figures(load(os.path.join(base, run["folder"])), b["class"], b["variant"]))
    if not pts:
        return ["(no counted run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    rr = first["klass"] == "reqresp"
    unit = "request" if rr else "message"
    head = ["%s" % first["param"], "variant", "runs", "req/s" if rr else "msg/s"]
    if rr:
        head += ["rtt p50 us", "rtt p99 us", "rtt p99.9 us"]
    head += ["cpu ns / %s" % unit, "dgrams / %s" % unit, "conf B / %s" % unit, "retx", "dup blocks", "retx share", "drops / %s" % unit]
    if not rr:
        head += ["pkts/s tx"]
    out = ["### `%s` (class %s, varied `%s`)\n" % (sweep, first["klass"], first["param"]), "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[0])):
        p = pts[key]
        f = p["figs"]
        cells = [ag.value_text(p["param"], p["value"]), p["variant"], str(len(f)), fmt(med([x["rate"] for x in f]), 6)]
        if rr:
            cells += [fmt(med([x[k] for x in f]), 5) for k in ("rtt_p50", "rtt_p99", "rtt_p999")]
        cells += [fmt(med([x["cpu_ns"] for x in f]), 5), fmt(med([x["dgrams"] for x in f]), 4), fmt(med([x["conf_bytes"] for x in f]), 4),
                  fmt(med([x["retx"] for x in f]), 4), fmt(med([x["dup"] for x in f]), 4), fmt(med([x["retx_share"] for x in f]), 3), fmt(med([x["drops"] for x in f]), 3)]
        if not rr:
            cells += [fmt(med([x["pps_tx"] for x in f]), 6)]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants", help="comma list; default every variant of the runs")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("extras.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join(table(a.runs_dir, s, variants)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
