#!/usr/bin/env python3
"""neutrality.py: the primary-workload sweeps on two builds, taken alternately, and the table of the two.

  neutrality.py takes REF_TREE NEW_TREE --runs DIR [--only SWEEP=VALUE,..] [--repeats N]   (N: only the first N of the sweep's repeats;
      for more pairs of a point, take it again into another DIR)
      REF_TREE and NEW_TREE are clean checkouts built by their own tools/bench_build.sh (results/p4a/build_pair.sh). Every run is
      one invocation of this tree's tools/bench/run.py, variant `unoptimized`, with --repo, --peer and --build-dir naming the
      build; its runs go to DIR/ref or DIR/new. Order: repeat by repeat, sweep by sweep, point by point, the two builds one right
      after the other, and which goes first changes from pair to pair. A run with a flag other than the power state's is moved to
      DIR/aside/ and taken once more. DIR/takes.csv gets a line per run (the state the runner read, load, flags). A second
      invocation skips complete runs. Exit status: 0 every run complete, 1 one failed twice or was refused.

  neutrality.py table REF_RESULTS NEW_RESULTS [--noise FILE] [--runs DIR]
      The two folders tools/bench/report.py wrote: per point the medians of the primary metric, their ratio against the noise
      bound (lib/noisebound.py, as `suite.py compare` reads it), each build's spread, the pairs of one repeat in which the new
      build was the slower, and the ratios of round trip and CPU per unit (those have no noise bound: shown, not judged).
      With --runs, a line per sweep on what the runs of both builds show of messages given up and of retransmissions.
      Exit status: 0 every point inside the bound, 1 at least one outside.
"""
import argparse
import csv
import glob
import json
import os
import shutil
import statistics
import subprocess
import sys
import time
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
from lib import aggregate as ag  # noqa: E402
from lib import noisebound as nz  # noqa: E402

VARIANT = "unoptimized"
# sweep -> the values taken (None: every value of the file)
SWEEPS = (("reqresp_outstanding_mtu9000", None), ("reqresp_outstanding_mtu1500", None), ("msgsize_iops", ("64B", "1KiB")), ("msgsize_bulk", ("1MiB",)))
POWER_FLAGS = ("power_state",)


def sweep_file(name):
    with open(os.path.join(ROOT, "tools", "bench", "sweeps", name + ".toml"), "rb") as f:
        return tomllib.load(f)


def plan(only, repeats):
    """[(sweep, value text, repeat, pair index)]: repeat-major."""
    points = []
    for name, values in SWEEPS:
        doc = sweep_file(name)
        values = [str(v) for v in (values or doc["vary"]["values"])]
        if only:
            if name not in only:
                continue
            values = [v for v in values if v in only[name]]
        points += [(name, v, min(repeats or doc["run"]["repeats"], doc["run"]["repeats"])) for v in values]
    out = []
    for r in range(1, max((p[2] for p in points), default=0) + 1):
        for i, (name, v, n) in enumerate(points):
            if r <= n:
                out.append((name, v, r, i + r))
    return out


def run_folder(runs, sweep, value, repeat):
    for d in sorted(glob.glob(os.path.join(runs, sweep, "%s.*.r%d.*" % (VARIANT, repeat)))):
        try:
            with open(os.path.join(d, "plan.json")) as f:
                p = json.load(f)
        except (OSError, ValueError):
            continue
        v = list(p["vary"].values())[0]
        if ag.value_text(list(p["vary"])[0], v) == value or str(v) == value:
            return d
    return None


def invoke(side, tree, a, sweep, value, repeat, log):
    build = os.path.join(tree, "build", "bench-release")
    argv = [sys.executable, os.path.join(ROOT, "tools", "bench", "run.py"), sweep, "--only", "variant=" + VARIANT, "--only", "value=" + value,
            "--only", "repeat=%d" % repeat, "--runs-dir", os.path.join(a.runs, side), "--repo", tree,
            "--peer", os.path.join(build, "src", "peer", "mdp_peer"), "--build-dir", build]
    r = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True)
    log.write("$ %s\n%s%s# exit %d\n" % (" ".join(argv), r.stdout, r.stderr, r.returncode))
    log.flush()
    return r.returncode


def describe(folder):
    """(state, flags, orientation reasons, load average, busy share, rate) of a run folder."""
    try:
        with open(os.path.join(folder, "status.json")) as f:
            state = json.load(f)["state"]
        with open(os.path.join(folder, "run.json")) as f:
            rec = json.load(f)
    except (OSError, ValueError, KeyError, TypeError):
        return "no record", [], [], "", "", ""
    b = rec["bench"]
    rates = [p["summary"]["msgs_per_s"] for p in rec["peers"] if p["summary"]["role"] in ("sender", "both")]
    load = b["load_average"]
    return (state, [f["flag"] for f in b["flags"]], b["orientation_reasons"],
            load[0] if isinstance(load, list) else json.dumps(load), b["busy_share_of_cpus"], sum(rates))


def takes(a):
    trees = {"ref": os.path.abspath(a.ref_tree), "new": os.path.abspath(a.new_tree)}
    a.runs = os.path.abspath(a.runs)
    os.makedirs(a.runs, exist_ok=True)
    only = None
    if a.only:
        only = {k: v.split(",") for k, v in (o.split("=", 1) for o in a.only)}
    todo = plan(only, a.repeats)
    table = os.path.join(a.runs, "takes.csv")
    fresh = not os.path.exists(table)
    bad = []
    with open(table, "a", newline="") as tf, open(os.path.join(a.runs, "takes.log"), "a") as log:
        w = csv.writer(tf)
        if fresh:
            w.writerow(("started", "order", "side", "sweep", "value", "repeat", "attempt", "state", "flags", "orientation_reasons", "load_average_1m", "busy_share", "msgs_per_s"))
        for n, (sweep, value, repeat, pair) in enumerate(todo, 1):
            order = ("ref", "new") if pair % 2 == 0 else ("new", "ref")
            for position, side in enumerate(order, 1):
                runs = os.path.join(a.runs, side)
                for attempt in (1, 2):
                    old = run_folder(runs, sweep, value, repeat)
                    if old and attempt == 1 and describe(old)[0] == "complete":
                        break
                    started = time.strftime("%H:%M:%S")
                    code = invoke(side, trees[side], a, sweep, value, repeat, log)
                    folder = run_folder(runs, sweep, value, repeat)
                    state, flags, reasons, load, busy, rate = describe(folder) if folder else ("no folder", [], [], "", "", "")
                    w.writerow((started, position, side, sweep, value, repeat, attempt, state, " ".join(flags), "; ".join(reasons), load, busy, rate))
                    tf.flush()
                    other = [f for f in flags if f not in POWER_FLAGS]
                    print("%d/%d %s %s=%s r%d: %s %s %s" % (n, len(todo), side, sweep, value, repeat, state, rate, " ".join(other)), flush=True)
                    if code == 0 and state == "complete" and not other:
                        break
                    if code == 3:
                        print("refused: see %s" % log.name)
                        return 1
                    if attempt == 1 and folder:
                        aside = os.path.join(a.runs, "aside", side, sweep)
                        os.makedirs(aside, exist_ok=True)
                        shutil.move(folder, os.path.join(aside, os.path.basename(folder)))
                    elif code != 0 or state != "complete":
                        bad.append("%s %s=%s r%d: %s" % (side, sweep, value, repeat, state))
    for b in bad:
        print("failed twice: " + b)
    return 1 if bad else 0


# ------------------------------------------------------------------------------------------------------------------ table
def read_csv(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def used_runs(folder, sweep):
    """{(value, repeat): primary} of the counted runs of a report folder."""
    rows = read_csv(os.path.join(folder, sweep + ".runs.csv"))
    primary = "payload_gbytes_per_s" if sweep.endswith("bulk") else "messages_per_s"
    return {(r["value"], r["repeat"]): float(r[primary]) for r in rows if r["variant"] == VARIANT and r["kind"] == "used" and r[primary]}


def ratio_of(ra, rb, column):
    if not ra.get(column) or not rb.get(column) or float(ra[column]) == 0:
        return "-"
    return "%.3f" % (float(rb[column]) / float(ra[column]))


def table(a):
    noise = nz.load(a.noise)
    outside = 0
    total = 0
    print("| sweep | value | runs used ref / new | median ref | median new | new / ref | bound | spread ref / new | pairs with new below ref | p50 new / ref | p99 new / ref | cpu per unit new / ref | verdict |")
    print("| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |")
    for sweep, only in SWEEPS:
        doc = sweep_file(sweep)
        values = [str(v) for v in (only or doc["vary"]["values"])]
        ref = {r["value"]: r for r in read_csv(os.path.join(a.ref, sweep + ".csv")) if r["variant"] == VARIANT}
        new = {r["value"]: r for r in read_csv(os.path.join(a.new, sweep + ".csv")) if r["variant"] == VARIANT}
        ur, un = used_runs(a.ref, sweep), used_runs(a.new, sweep)
        for v in values:
            total += 1
            ra, rb = ref.get(v), new.get(v)
            if not ra or not rb or not ra["primary_median"] or not rb["primary_median"]:
                outside += 1
                print("| `%s` | %s | %s | - | - | - | - | - | - | - | - | - | no median on a side |" % (sweep, v, "-"))
                continue
            ratio = float(rb["primary_median"]) / float(ra["primary_median"])
            bound, _what = noise.bound(sweep, ra["class"], VARIANT, VARIANT, v)
            spreads = [float(x["spread_range_over_median"] or "nan") * 100 for x in (ra, rb)]
            reps = sorted({k[1] for k in ur if k[0] == v} & {k[1] for k in un if k[0] == v})
            below = sum(1 for r in reps if un[(v, r)] < ur[(v, r)])
            out = round(abs(ratio - 1) * 100, 6) > bound
            outside += out
            verdict = "OUTSIDE" if out else "inside"
            if max(spreads) > bound:
                verdict += ", a spread above the bound"
            print("| `%s` | %s | %s / %s | %.6g | %.6g | %.3f | %g %% | %.1f %% / %.1f %% | %d of %d | %s | %s | %s | %s |" % (
                sweep, v, ra["runs_used"], rb["runs_used"], float(ra["primary_median"]), float(rb["primary_median"]), ratio, bound, spreads[0], spreads[1],
                below, len(reps), ratio_of(ra, rb, "rtt_p50_us_median"), ratio_of(ra, rb, "rtt_p99_us_median"), ratio_of(ra, rb, "cpu_ns_per_unit_median"), verdict))
    print()
    print("%d points, %d outside the bound or without a median." % (total, outside))
    if a.runs:
        print()
        given_up(a.runs)
    return 1 if outside else 0


def given_up(runs):
    """What the records of the runs say about messages given up and sent again (a retransmission counts when it is decided, F-071)."""
    print("| build | sweep | run records | runs with a message given up (`tx_timed_out`) | runs with a data datagram sent again | data datagrams sent again, all runs | datagrams the senders decided to send, all runs |")
    print("| --- | --- | --- | --- | --- | --- | --- |")
    for side in ("ref", "new"):
        for sweep, _ in SWEEPS:
            records = []
            for path in sorted(glob.glob(os.path.join(runs, side, sweep, VARIANT + ".*", "run.json"))):
                with open(path) as f:
                    records.append(json.load(f))
            gave = retx_runs = retx = decided = 0
            for rec in records:
                sums = [p["summary"] for p in rec["peers"]]
                gave += any(s["tx_timed_out"] > 0 or s["requests_timed_out"] > 0 for s in sums)
                counters = [s["stats"]["counters"] for s in sums]
                n = sum(c["tx_decided_retransmission_packets"] for c in counters)
                retx += n
                retx_runs += n > 0
                decided += sum(c["tx_decided_packets"] for c in counters)
            print("| %s | `%s` | %d | %d | %d | %d | %d |" % (side, sweep, len(records), gave, retx_runs, retx, decided))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("takes")
    t.add_argument("ref_tree")
    t.add_argument("new_tree")
    t.add_argument("--runs", required=True)
    t.add_argument("--only", action="append", metavar="SWEEP=VALUE,..")
    t.add_argument("--repeats", type=int)
    c = sub.add_parser("table")
    c.add_argument("ref")
    c.add_argument("new")
    c.add_argument("--noise", default=os.path.join(ROOT, "results", "noise.json"))
    c.add_argument("--runs")
    a = ap.parse_args(argv)
    return takes(a) if a.cmd == "takes" else table(a)


if __name__ == "__main__":
    sys.exit(main())
