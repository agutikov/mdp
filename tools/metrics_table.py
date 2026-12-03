#!/usr/bin/env python3
"""metrics_table.py RUN_DIR [--peer NAME] [--page NN ...]

Prints, for every metric of the catalogue (docs/metrics/NN-*.md), the values of the fields its page names (the `Names`
line) in one peer of a run record (RUN_DIR/run.json, docs/run-record.md): the summary of the peer, the library
statistics inside it (counters, gauges, io, socket, histograms), the collectors' document and the verdict evidence.
A field the record does not hold for this peer is listed as `-`; a collector figure that could not be taken is
`unavailable (reason)`, never a number. A metric none of whose fields is in the record prints
`not in this run` with the status of its page: this is how a report shows that every metric of the ideas' table is
present in a run or unavailable with a reason.

  --peer NAME   the peer of run.json to read (default: the first)
  --page NN     only the page(s) NN of the catalogue (01 ... 13)

Read-only: reads run.json and the catalogue pages; writes nothing.
"""
import argparse
import csv
import glob
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
STRUCTURAL = {"latency", "queue_wait", "confirm", "network", "receive_wait", "count", "trace",
              "threads", "series", "peers", "latency_histograms", "recovery_histograms", "message_trace_capacity", "mode", "verify",
              "progress", "peers", "limit_rx_queue", "recovery"}


def leaves(obj, out, path=""):
    """Every scalar and every histogram (a dict with count and p50) of obj by key; the first one met keeps the name."""
    if isinstance(obj, dict):
        if "count" in obj and ("p50_ns" in obj or "p50" in obj):
            out.setdefault(path.rsplit(".", 1)[-1], obj)
            return
        if obj.get("available") is False:
            out.setdefault(path.rsplit(".", 1)[-1], obj)
            return
        for k, v in obj.items():
            if isinstance(v, (dict, list)):
                leaves(v, out, path + "." + k if path else k)
            else:
                out.setdefault(k, v)
    elif isinstance(obj, list):
        if obj and isinstance(obj[0], dict):
            leaves(obj[0], out, path)


def flat_of(peer):
    s = peer["summary"]
    st = s.get("stats", {})
    c = peer["collectors"]
    out = {}
    for part in ([{k: v for k, v in s.items() if k not in ("stats", "sources")}, st.get("counters", {}), st.get("gauges", {}),
                  st.get("io", {}), st.get("socket", {})] +
                 [st.get("latency", {}), st.get("recovery", {})] +
                 [c.get(k, {}) for k in ("process", "derived", "perf", "allocations", "stability", "sockets")] +
                 [c.get("kernel", {}).get(k, {}) for k in ("udp", "ip", "softirq")] +
                 [peer.get("verdicts", {}).get("evidence", {})]):
        leaves(part, out)
    if st.get("peers"):
        pc = st["peers"][0]
        for k in ("counters", "gauges"):
            for n, v in pc.get(k, {}).items():
                out.setdefault(n, v)
        for n, v in pc.items():
            if not isinstance(v, (dict, list)):
                out.setdefault(n, v)
    for n, v in st.get("latency", {}).items():
        out.setdefault(n, v)
    for n, v in st.get("recovery", {}).items():
        out.setdefault(n, v)
    for n, v in st.get("trace", {}).items():
        out.setdefault(n, v)
    for n, v in st.get("latency", {}).get("confirm", {}).items():
        out.setdefault(n, v)  # count, sum_ns, p50_ns ... of the first histogram, for the pages that name the columns
    for n, v in c.items():
        if isinstance(v, dict) and v.get("available") is False:
            out.setdefault(n, v)
    return out


def series_rates(run_dir, name):
    """Rates and peaks the summary does not hold, from the peer's instance rows of series.csv (docs/run-record.md): the change of a
    counter from the first to the last sample over the time between them, and the highest sampled value of each gauge."""
    path = os.path.join(run_dir, "series.csv")
    if not os.path.exists(path):
        return None
    rows = [r for r in csv.DictReader(open(path)) if r["run_peer"] == name and r["scope"] == "instance"]
    if len(rows) < 2:
        return None
    dt = (float(rows[-1]["t_ms"]) - float(rows[0]["t_ms"])) / 1000.0
    out = {"samples": len(rows), "seconds": dt}
    if dt > 0:
        for c in ("tx_bytes", "rx_bytes", "sendmmsg_calls", "recvmmsg_calls"):
            out[c + "_per_s"] = (float(rows[-1][c]) - float(rows[0][c])) / dt
    for g in ("pending_transmissions", "pending_confirmations", "incomplete_messages", "reassembly_bytes", "delivery_queue_length"):
        out[g + "_sampled_max"] = max(float(r[g]) for r in rows)
    return out


def fmt(v):
    if isinstance(v, dict):
        if v.get("available") is False:
            return "unavailable (%s)" % v.get("reason", "no reason given")
        unit = " ns" if "p50_ns" in v else ""
        sfx = "_ns" if "p50_ns" in v else ""
        return "{n=%s p50=%s p99=%s p99.9=%s max=%s%s}" % (v["count"], v["p50" + sfx], v["p99" + sfx], v["p999" + sfx], v["max" + sfx], unit)
    if isinstance(v, float):
        return "%.6g" % v
    return str(v)


def pages():
    """The metrics of the catalogue pages: page number, name, the fields of the `Names` line, status, headline flag."""
    metrics = []
    for path in sorted(glob.glob(os.path.join(ROOT, "docs", "metrics", "[0-9][0-9]-*.md"))):
        nn = os.path.basename(path)[:2]
        cur = None
        for line in open(path):
            m = re.match(r"### `(\w+)`", line)
            if m:
                cur = {"page": nn, "metric": m.group(1), "names": [], "status": "", "headline": False, "checks": []}
                metrics.append(cur)
            elif cur is not None:
                if line.startswith("- **Names:**"):
                    cur["names"] = re.findall(r"`(\w+)`", line)
                elif line.startswith("- **Check:**"):
                    cur["checks"] = re.findall(r"`(\w+)`", line)
                elif line.startswith("- **Status:**"):
                    cur["status"] = line.split("**Status:**")[1].strip()
                elif line.startswith("- **Headline:**"):
                    cur["headline"] = True
    return metrics


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("run_dir")
    ap.add_argument("--peer")
    ap.add_argument("--page", nargs="*", default=[])
    a = ap.parse_args()
    run = json.load(open(os.path.join(a.run_dir, "run.json")))
    peers = run["peers"]
    peer = next((p for p in peers if p["name"] == a.peer), None) if a.peer else peers[0]
    if peer is None:
        print("no peer %s in the record (peers: %s)" % (a.peer, ", ".join(p["name"] for p in peers)), file=sys.stderr)
        return 2
    flat = flat_of(peer)
    print("run %s, peer %s, %s" % (a.run_dir, peer["name"], run["fingerprint"].get("label", "")))
    absent = []
    for m in pages():
        if a.page and m["page"] not in a.page:
            continue
        names = [n for n in m["names"] if n not in STRUCTURAL or isinstance(flat.get(n), dict)]
        found = [(n, flat[n]) for n in names if n in flat]
        head = "%s %s%s [%s]" % (m["page"], m["metric"], " (headline)" if m["headline"] else "", m["status"])
        if not m["names"]:
            print("%s: no field of its own (a property of the other metrics' percentiles; held by %s)" % (head, ", ".join(m["checks"])))
            continue
        if not found:
            absent.append(m["metric"])
            print("%s: not in this run (%s)" % (head, "no field of the page is in the record of this peer"))
            continue
        print("%s: %s" % (head, ", ".join("%s=%s" % (n, fmt(v)) for n, v in found)))
    sr = series_rates(a.run_dir, peer["name"])
    if sr and (not a.page or {"01", "10", "08"} & set(a.page)):
        print("from series.csv (instance rows of this peer): " + ", ".join("%s=%s" % (k, fmt(v)) for k, v in sr.items()))
    if absent:
        print("not in this peer's record: %s" % ", ".join(absent))
    return 0


if __name__ == "__main__":
    sys.exit(main())
