#!/usr/bin/env python3
"""ceilings.py RUNS_DIR SWEEP... [--variants A,B]: the raw-transport ceilings of the runs, one row per point, as Markdown on standard output.

The reports leave a run with any flag out of a median; the iperf2 runs always have one (they are wire rate, never eligible) and a
ceiling is read against all of the baselines, so this reads the complete runs of the named sweeps directly: a run counts when its only
flags are the power state and a collector that could not take its stability figure, and its verdicts did not fail. Per point
(variant, value): runs counted of runs read, the median, smallest and largest of the primary rate, the spread (range / median) and the
CPU per message. Nothing is written; every number is of the records under RUNS_DIR.

    python3 tools/bench/ceilings.py runs msgsize_iops cores_iops --variants tcp_framed,udp_mmsg,iperf_tcp,iperf_udp
    python3 tools/bench/ceilings.py runs reqresp_offered_load offered_load_iops --calibration    # what the runner's calibrate driver measured
"""
import argparse
import json
import os
import re
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import aggregate as ag  # noqa: E402

TOLERATED = ("power_state", "collector_missing")


def counts(run):
    if run["state"] != "complete" or run["metrics"] is None or run["bench"] is None:
        return False
    if any(f["flag"] not in TOLERATED for f in run["bench"]["flags"]):
        return False
    return not any(r.startswith("verdict_failed") for r in run["reasons"])


def points(runs_dir, sweep):
    """{(variant, value-key): {"value", "variant", "class", "runs": [run], "read": n}} in the order of the sweep's values."""
    out = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b:
            continue
        key = (b["variant"], ag.value_key(b["value"]))
        p = out.setdefault(key, {"variant": b["variant"], "value": b["value"], "klass": b["class"], "param": b["parameter"], "runs": [], "read": 0})
        p["read"] += 1
        if counts(run):
            p["runs"].append(run)
    return out


def table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep)
    if not pts:
        return ["(no run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    primary = ag.PRIMARY[first["klass"]]
    unit = "GB/s payload" if primary == "payload_gbytes_per_s" else "msg/s"
    out = ["### `%s` (class %s, varied `%s`; rate is %s)\n" % (sweep, first["klass"], first["param"], unit),
           "| %s | variant | runs counted / read | median | min .. max | spread (range / median) | cpu ns per %s | GB/s payload (median) |" % (
               first["param"], "byte" if primary == "payload_gbytes_per_s" else "message"),
           "| --- | --- | --- | --- | --- | --- | --- | --- |"]
    for (variant, vk) in sorted(pts, key=lambda k: (k[1], k[0])):
        if variants and variant not in variants:
            continue
        p = pts[(variant, vk)]
        vals = [r["metrics"].get(primary) for r in p["runs"] if r["metrics"].get(primary) is not None]
        if not vals:
            out.append("| %s | %s | 0 / %d | - | - | - | - | - |" % (ag.value_text(p["param"], p["value"]), variant, p["read"]))
            continue
        med = statistics.median(vals)
        cpu_name = "cpu_ns_per_byte" if primary == "payload_gbytes_per_s" else "cpu_ns_per_unit"
        cpu = [r["metrics"].get(cpu_name) for r in p["runs"] if r["metrics"].get(cpu_name) is not None]
        gb = [r["metrics"].get("payload_gbytes_per_s") for r in p["runs"] if r["metrics"].get("payload_gbytes_per_s") is not None]
        out.append("| %s | %s | %d / %d | %.6g | %.6g .. %.6g | %.1f %% | %s | %s |" % (
            ag.value_text(p["param"], p["value"]), variant, len(vals), p["read"], med, min(vals), max(vals),
            100 * (max(vals) - min(vals)) / med if med else float("nan"),
            ("%.4g" % statistics.median(cpu)) if cpu else "-", ("%.4g" % statistics.median(gb)) if gb else "-"))
    out.append("")
    return out


def calibrations(runs_dir, sweep):
    """{variant: [(value, reference msg/s)]}: what the runner's calibrate driver measured (runs/SWEEP/_calibration/VARIANT.PARAM=VALUE.r1.HASH)."""
    base = os.path.join(runs_dir, sweep, "_calibration")
    out = {}
    for name in sorted(os.listdir(base)) if os.path.isdir(base) else []:
        m = re.fullmatch(r"(.+?)\.[A-Za-z_]+=(.+)\.r1\.[0-9a-f]+", name)
        try:
            with open(os.path.join(base, name, "calibration.json")) as f:
                ref = json.load(f)["reference_messages_per_s"]
        except (OSError, ValueError, KeyError):
            continue
        if m:
            out.setdefault(m.group(1), []).append((m.group(2), ref))
    return out


def calibration_table(runs_dir, sweep):
    cal = calibrations(runs_dir, sweep)
    if not cal:
        return ["(no calibration under %s/%s)" % (runs_dir, sweep), ""]
    out = ["### `%s`: the closed-loop rate the runner calibrates for 100 %% (one calibration per offered-load value of a variant)\n" % sweep,
           "| variant | calibrations | median msg/s | min .. max | range / median | per value (msg/s) |", "| --- | --- | --- | --- | --- | --- |"]
    for variant, rows in sorted(cal.items()):
        vals = [r for _v, r in rows]
        med = statistics.median(vals)
        order = sorted(rows, key=lambda r: (not r[0].replace(".", "").isdigit(), float(r[0]) if r[0].replace(".", "").isdigit() else 0, r[0]))
        out.append("| %s | %d | %.6g | %.6g .. %.6g | %.1f %% | %s |" % (variant, len(vals), med, min(vals), max(vals), 100 * (max(vals) - min(vals)) / med,
                                                                          ", ".join("%s: %.0f" % (v, r) for v, r in order)))
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants", help="comma list; default every variant of the runs")
    ap.add_argument("--calibration", action="store_true", help="the calibrated reference rates of the offered-load sweeps named, not the ceilings")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("ceilings.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join(calibration_table(a.runs_dir, s) if a.calibration else table(a.runs_dir, s, variants)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
