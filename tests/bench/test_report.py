#!/usr/bin/env python3
"""test_report.py: the aggregation and the report of tools/bench/report.py. Counts, sets and bytes only: no timing.

  * statistics against values worked out by hand (odd and even counts, quartiles by linear interpolation, one repeat)
  * a point's numbers made of known runs: throughput, round trip, CPU per request
  * every reason a run is left out, one case each: the numbers are those of the good runs, the reason is listed
  * orientation mode: only the power state and the quick override are let in, labelled, on the tables and on the plots
  * a damaged or missing record, a status that is not complete: reported, counted, exit status 1, in no number
  * the noise bound: the class's bound of `noise.json`, a listed point's own on either side of a comparison, `--noise-bound` over both,
    the sweep's limit when there is no file, a file that is not valid is a usage error, the file under --out is the default
  * the same runs give the same bytes; --check finds a changed, missing or stale file and a picture that does not match its source
  * the classes never share a page table or an axis; the fingerprint is the first block of every page
  * the fixtures are those the generator makes, and read like the schemas of the record
"""
import copy
import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, HERE)
import make_report_fixtures as fx  # noqa: E402
import report  # noqa: E402
from lib import aggregate as ag  # noqa: E402
from lib import noisebound as nz  # noqa: E402
from lib import plots  # noqa: E402

REPORT_PY = os.path.join(ROOT, "tools", "bench", "report.py")
FIXTURE_RUNS = os.path.join(HERE, "fixtures", "runs")
FIXTURE_RESULTS = os.path.join(HERE, "fixtures", "results")
HAVE_MPL = plots.renderer_version() is not None
failures = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAIL: " + what)


def close(a, b):
    return a is not None and abs(a - b) <= 1e-6 * max(1.0, abs(b))


# ---------------------------------------------------------------------------------------------------------------- helpers
def point(base, sweep, variant, value, rates, klass="reqresp", param="outstanding"):
    """One run per rate; noise-free round trips (p50 = 100 us) and a CPU figure of 1000 ns per message."""
    ids = []
    for i, rate in enumerate(rates, 1):
        rid, b, rec = fx.run_record(sweep, klass, variant, param, value, i, rate, 4096, (100.0, 200.0, 300.0), 1000.0)
        fx.write_run(base, sweep, rid, b, rec)
        ids.append(rid)
    return ids


def make(tmp, name="runs"):
    d = os.path.join(tmp, name)
    os.makedirs(d, exist_ok=True)
    return d


def sweep_of(base, sweep, orientation=False, **kw):
    files, problems, sweeps = report.generate(base, orientation, [sweep], with_plots=False, svg=False, **kw)
    return files, problems, sweeps[0]


def csv_rows(data):
    return list(csv.DictReader(io.StringIO(data.decode())))


def cli(*args):
    r = subprocess.run([sys.executable, REPORT_PY] + list(args), capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr


# -------------------------------------------------------------------------------------------------------------- statistics
def test_statistics():
    s = ag.stats_of([5, 1, 3, 2, 4])  # odd: sorted 1 2 3 4 5, quartile positions 1 and 3
    check((s["median"], s["min"], s["max"], s["q1"], s["q3"], s["n"]) == (3, 1, 5, 2, 4, 5), "odd count: median 3, quartiles 2 and 4, got %r" % s)
    s = ag.stats_of([4, 1, 3, 2])  # even: median (2+3)/2, positions 0.75 and 2.25
    check((s["median"], s["q1"], s["q3"]) == (2.5, 1.75, 3.25), "even count: median 2.5, quartiles 1.75 and 3.25, got %r" % s)
    s = ag.stats_of([10, 20])
    check((s["median"], s["q1"], s["q3"]) == (15, 12.5, 17.5), "two values: median 15, quartiles 12.5 and 17.5")
    s = ag.stats_of([7])
    check((s["median"], s["min"], s["max"], s["q1"], s["q3"]) == (7, 7, 7, 7, 7), "one value")
    check(ag.spread_of(s, "range_over_median") is None, "one repeat has no spread")
    s = ag.stats_of([90, 100, 110])
    check(close(ag.spread_of(s, "range_over_median"), 0.2), "range over median of 90 100 110 is 0.2")
    check(close(ag.spread_of(s, "iqr_over_median"), 0.1), "IQR over median of 90 100 110 is (105 - 95) / 100")
    s = ag.stats_of([0, 0, 0])
    check(ag.spread_of(s, "range_over_median") is None, "a zero median has no spread")


def test_point_numbers(tmp):
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [500, 100, 300, 200, 400])
    point(base, "swp", "unoptimized", 256, [100, 200, 300, 400])
    files, _p, sw = sweep_of(base, "swp")
    rows = {r["value"]: r for r in csv_rows(files["swp.csv"])}
    r = rows["16"]
    check(float(r["messages_per_s_median"]) == 300 and float(r["messages_per_s_min"]) == 100 and float(r["messages_per_s_max"]) == 500,
          "five repeats: median 300, min 100, max 500: %r" % {k: v for k, v in r.items() if k.startswith("messages_per_s")})
    check(float(r["messages_per_s_q1"]) == 200 and float(r["messages_per_s_q3"]) == 400, "five repeats: quartiles 200 and 400")
    check(r["repeats"] == "5" and r["runs_used"] == "5", "repeat count 5")
    check(close(float(r["spread_range_over_median"]), 400 / 300) and close(float(r["spread_iqr_over_median"]), 200 / 300), "spreads 4/3 and 2/3")
    r = rows["256"]
    check(float(r["messages_per_s_median"]) == 250 and float(r["messages_per_s_q1"]) == 175 and float(r["messages_per_s_q3"]) == 325,
          "four repeats: median 250, quartiles 175 and 325")
    # round trip is the load source's, CPU per request is (sum of cpu) / requests: two peers of 1000 ns per message, two messages
    # handled per request at each: 4 x 1000 ns
    check(float(r["rtt_p99_us_median"]) == 200 and float(r["rtt_p50_us_median"]) == 100 and float(r["rtt_p999_us_median"]) == 300, "round trips")
    check(close(float(r["cpu_ns_per_unit_median"]), 4000.0), "CPU per request is 4000 ns, got %s" % r["cpu_ns_per_unit_median"])
    check(close(float(r["payload_gbytes_per_s_median"]), 250 * 4096 / 1e9), "payload GB/s")
    check(r["commit"] == fx.COMMIT[:12] and r["sweep_file"] == "(no sweep file)", "commit and sweep file columns")
    check(r["eligible"] == "yes" and r["status"] == "result" and r["fingerprint"].startswith("kernel 6.0.0-fixture"), "eligible, status, fingerprint")


# ------------------------------------------------------------------------------------------------------------- exclusions
CASES = {
    "verdict_failed": {"flags": [("verdict_failed", "verdicts", "integrity")], "failed": ["integrity"]},
    "collector_missing": {"flags": [("collector_missing", "collectors", "req: perf unavailable")]},
    "dirty_tree": {"flags": [("dirty_tree", "clean_tree", "tracked files differ")], "dirty": True},
    "noisy_neighbour": {"flags": [("noisy_neighbour", "environment", "other work used 40%")]},
    "environment_changed": {"flags": [("environment_changed", "environment", "check differs")]},
    "build_not_release": {"flags": [("build_not_release", "environment", "build type is debug")]},
    "placement": {"flags": [("placement", "environment", "Cpus_allowed_list differs")]},
    "power_state": {"performance": False},
    "quick_override": {"quick": True},
    "verdicts of the record only": {"failed": ["unique_delivery"]},
}


def test_exclusions(tmp):
    base = make(tmp)
    good = [100, 200, 300]
    point(base, "swp", "unoptimized", 16, good)
    bad_ids = {}
    for name, kw in CASES.items():
        rid, b, rec = fx.run_record("swp", "reqresp", "unoptimized", "outstanding", 16, 4 + len(bad_ids), 1e9, 4096, (1.0, 1.0, 1.0), 1.0, **kw)
        fx.write_run(base, "swp", rid, b, rec)
        bad_ids[name] = rid
    files, problems, sw = sweep_of(base, "swp")
    check(not problems, "no damage")
    p = sw.ordered[0]
    check(len(p["used"]) == 3 and len(p["excluded"]) == len(CASES), "3 used, %d excluded: got %d, %d" % (len(CASES), len(p["used"]), len(p["excluded"])))
    check(p["stats"]["messages_per_s"]["median"] == 200 and p["stats"]["messages_per_s"]["max"] == 300, "no excluded run in the numbers")
    by = {r["folder"]: r for r in p["excluded"]}
    for name, rid in bad_ids.items():
        r = by.get(rid)
        check(r is not None, "%s: the run is excluded" % name)
        if r is None:
            continue
        word = {"power_state": "power_state", "quick_override": "quick_override", "verdicts of the record only": "verdict_failed"}.get(name, name)
        check(any(word in x for x in r["reasons"]), "%s: the reason is listed: %r" % (name, r["reasons"]))
        page = files["swp.md"].decode()
        check(rid in page, "%s: the run is named on the page" % name)
    check(re.search(r"\| swp\.csv|`swp\.csv`", files["swp.md"].decode()) is not None, "the page points at its csv")
    rr = {r["run_id"]: r for r in csv_rows(files["swp.runs.csv"]) if r["run_id"] in bad_ids.values()}
    check(all(r["kind"] == "excluded" and r["reasons"] for r in rr.values()) and len(rr) == len(CASES), "runs.csv lists each with its reasons")
    # a sweep with only excluded runs: a point with no numbers, said so
    base2 = make(tmp, "runs2")
    for i in (1, 2):
        rid, b, rec = fx.run_record("all", "reqresp", "unoptimized", "outstanding", 16, i, 100.0, 4096, (1.0, 1.0, 1.0), 1.0, flags=[CASES["dirty_tree"]["flags"][0]])
        fx.write_run(base2, "all", rid, b, rec)
    files2, _p, sw2 = sweep_of(base2, "all")
    row = csv_rows(files2["all.csv"])[0]
    check(row["status"] == "no numbers" and row["eligible"] == "no" and row["messages_per_s_median"] == "" and row["runs_used"] == "0",
          "a point whose runs are all excluded has no numbers: %r" % row["status"])


def test_orientation(tmp):
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 200, 300])
    for i, kw in ((4, {"performance": False}), (5, {"quick": True}), (6, {"performance": False, "flags": [("dirty_tree", "clean_tree", "x")], "dirty": True})):
        rid, b, rec = fx.run_record("swp", "reqresp", "unoptimized", "outstanding", 16, i, 1000.0, 4096, (1.0, 1.0, 1.0), 1.0, **kw)
        fx.write_run(base, "swp", rid, b, rec)
    files, _p, sw = sweep_of(base, "swp")
    p = sw.ordered[0]
    check(len(p["used"]) == 3 and p["status"] == "result" and not sw.orientation, "results mode: the orientation runs are left out")
    check("ORIENTATION ONLY" not in files["swp.md"].decode().split("## Runs not in the numbers")[0], "results mode: no label on the numbers")
    check(any("governor" in x or "profile" in x for r in p["excluded"] for x in r["reasons"]), "the power state is the listed reason")
    files, _p, sw = sweep_of(base, "swp", orientation=True)
    p = sw.ordered[0]
    check(len(p["used"]) == 5 and len(p["excluded"]) == 1, "orientation mode: power state and quick in, the dirty tree still out")
    check(p["status"] == "orientation only" and sw.orientation, "the point is orientation only")
    page = files["swp.md"].decode()
    check("ORIENTATION ONLY" in page and "orientation only" in page, "the page says orientation only")
    row = csv_rows(files["swp.csv"])[0]
    check(row["status"] == "orientation only" and row["eligible"] == "no", "csv row: orientation only, not eligible")
    check("ORIENTATION ONLY" in files["README.md"].decode() and "ORIENTATION ONLY" in files["class-reqresp.md"].decode(), "index and class page say it too")
    specs = plots.specs_of("swp", "reqresp", "outstanding", sw.ordered)
    check(specs and all(s["orientation_only"] for s in specs.values()), "every plot spec of the sweep is orientation only")
    if HAVE_MPL:
        for kind, s in specs.items():
            svg = plots.render(s, "swp.%s.plot.json" % kind, plots.canonical(s)).decode()
            check(svg.count("ORIENTATION ONLY") >= 2, "the picture of %s says ORIENTATION ONLY (title and mark)" % kind)
        s = plots.specs_of("swp", "reqresp", "outstanding", ag.ordered(ag.aggregate([r for r in sweep_of(base, "swp")[2].runs if r["kind"] == "used"])))
        svg = plots.render(s["throughput"], "t", plots.canonical(s["throughput"])).decode()
        check("ORIENTATION ONLY" not in svg, "a picture of results does not say it")


# -------------------------------------------------------------------------------------------------------------- damage
def test_zero_rate(tmp):
    """A run whose load made no progress in the window (an outage as long as the window) is a record with a rate of 0, not a damaged record; a record with no load source at all still is."""
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 200, 300])
    d = os.path.join(base, "swp")
    good = sorted(os.listdir(d))[0]
    with open(os.path.join(d, good, "run.json")) as f:
        rec = json.load(f)

    def clone(name, mutate):
        dst = os.path.join(d, name)
        shutil.copytree(os.path.join(d, good), dst)
        r = copy.deepcopy(rec)
        mutate(r)
        with open(os.path.join(dst, "run.json"), "w") as f:
            json.dump(r, f)

    def stalled(r):
        for p in r["peers"]:
            if p["summary"]["role"] in ("sender", "both"):
                p["summary"]["msgs_per_s"] = 0
                p["summary"]["payload_gbytes_per_s"] = 0

    def no_load(r):
        for p in r["peers"]:
            p["summary"]["role"] = "receiver"
    clone("z1-stalled", stalled)
    clone("z2-no-load", no_load)
    files, problems, sw = sweep_of(base, "swp")
    found = {r: p for _s, r, p in problems}
    check(set(found) == {"z2-no-load"} and "no load source" in found["z2-no-load"], "only the record with no load source is damaged: %r" % found)
    check(sw.counts["used"] == 4 and sw.counts["damaged"] == 1, "the run with a rate of 0 is used: %s" % sw.counts)
    st = sw.ordered[0]["stats"]["messages_per_s"]
    check(st["min"] == 0 and st["median"] == 150, "the rate of 0 is in the numbers (min %s, median %s)" % (st["min"], st["median"]))


def test_profile_folder(tmp):
    """The profile tool's folder beside the sweeps is not a sweep: no page, no damaged run, the sweeps' files unchanged, status 0."""
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 200, 300])
    rc0, out0, err0 = cli(base, "--out", os.path.join(tmp, "out0"), "--orientation")
    job = os.path.join(base, "profiles", "reqresp_open64")
    os.makedirs(os.path.join(job, "raw"))
    with open(os.path.join(job, "summary.txt"), "w") as f:
        f.write("profile reqresp_open64\n")
    rc, out, err = cli(base, "--out", os.path.join(tmp, "out1"), "--orientation")
    check(rc0 == 0 and rc == 0, "the report over the sweeps ends with status 0, with or without a profile folder beside them: %d %d %s" % (rc0, rc, err))
    check(tree(os.path.join(tmp, "out0")) == tree(os.path.join(tmp, "out1")), "a profile folder changes no file of the report")
    check(not os.path.exists(os.path.join(tmp, "out1", "profiles.md")), "no page is written for the profile folder")
    rc2, out2, err2 = cli(base, "--out", os.path.join(tmp, "out2"), "--orientation", "--sweep", "profiles")
    check(rc2 != 0, "the profile folder cannot be named as a sweep")


def test_damage(tmp):
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 200, 300])
    d = os.path.join(base, "swp")
    good = sorted(os.listdir(d))[0]
    with open(os.path.join(d, good, "run.json")) as f:
        rec = json.load(f)

    def clone(name, mutate=None, drop=(), status=None):
        dst = os.path.join(d, name)
        shutil.copytree(os.path.join(d, good), dst)
        if mutate:
            r = copy.deepcopy(rec)
            mutate(r)
            with open(os.path.join(dst, "run.json"), "w") as f:
                json.dump(r, f)
        for x in drop:
            os.remove(os.path.join(dst, x))
        if status:
            with open(os.path.join(dst, "status.json"), "w") as f:
                f.write(status)
        return name

    def no_field(r):
        del r["peers"][0]["summary"]["rtt_us_p50"]

    def other_sweep(r):
        r["bench"]["sweep"] = "elsewhere"
    clone("d1-truncated")
    with open(os.path.join(d, "d1-truncated", "run.json"), "w") as f:
        f.write('{"run_schema": 2, "bench": {')
    damaged = {
        "d1-truncated": "not valid JSON",
        clone("d2-missing", drop=("run.json",)): "run.json is missing",
        clone("d3-no-bench", mutate=lambda r: r.pop("bench")): "no bench section",
        clone("d4-no-field", mutate=no_field): "rtt_us_p50",
        clone("d5-wrong-sweep", mutate=other_sweep): "elsewhere",
        clone("d6-status", status="{broken"): "status",
        clone("d7-no-peers", mutate=lambda r: r.update(peers=[])): "no peers",
    }
    files, problems, sw = sweep_of(base, "swp")
    found = {r: p for _s, r, p in problems}
    check(set(found) == set(damaged), "every damaged run is reported: %r" % sorted(set(damaged) ^ set(found)))
    for name, word in damaged.items():
        check(word in found.get(name, ""), "%s: the problem says %r, got %r" % (name, word, found.get(name)))
    check(sw.counts["damaged"] == len(damaged) and sw.counts["used"] == 3, "counted: %d damaged, 3 used" % len(damaged))
    check(sw.ordered[0]["stats"]["messages_per_s"]["median"] == 200, "a damaged run is in no number")
    readme = files["README.md"].decode()
    check("## Damaged run records" in readme and all(n in readme for n in damaged), "the index lists them")
    check(all(n in files["swp.md"].decode() for n in damaged), "the sweep page lists them")
    out = os.path.join(tmp, "out")
    rc, _o, err = cli(base, "--out", out, "--no-plots")
    check(rc == 1 and "DAMAGED" in err, "the command fails and says so (exit %d)" % rc)
    check(os.path.exists(os.path.join(out, "swp.md")), "the report is still written")
    # a run not complete is listed with the reason of its status, and is no damage
    base2 = make(tmp, "runs2")
    ids = point(base2, "swp", "unoptimized", 16, [100, 200, 300])
    for state in ("refused", "failed", "incomplete", "running"):
        fx.write_run(base2, "swp", "x." + state, fx.run_record("swp", "reqresp", "unoptimized", "outstanding", 16, 9, 1, 4096, (1, 1, 1), 1)[1], None, state, "because " + state)
    files, problems, sw = sweep_of(base2, "swp")
    check(not problems and sw.counts["not run"] == 4, "not run: 4, no damage")
    check(all(("because " + s) in files["swp.md"].decode() for s in ("refused", "failed", "incomplete", "running")), "their reasons are on the page")
    # the original has no record: listed, ineligible, never in a median
    rid, b, rec = fx.run_record("swp", "reqresp", "original", "outstanding", 16, 1, 1, 4096, (1, 1, 1), 1,
                                flags=[("no_verdicts", "verdicts", "packets per second only")])
    fx.write_run(base2, "swp", rid, b, rec)
    files, problems, sw = sweep_of(base2, "swp")
    orig = [p for p in sw.ordered if p["variant"] == "original"][0]
    check(not problems and not orig["used"] and len(orig["excluded"]) == 1 and orig["status"] == "no numbers", "the original is excluded, not damaged")


# ------------------------------------------------------------------------------------------------------------ comparison
def test_comparison(tmp):
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 100, 100])
    point(base, "swp", "tcp_framed", 16, [105, 105, 105])
    point(base, "swp", "udp_mmsg", 16, [150, 150, 150])
    point(base, "swp", "udp_raw", 16, [50, 50, 50])
    files, _p, sw = sweep_of(base, "swp", bound=10.0)
    rows = {r["variant"]: r for r in csv_rows(files["swp.compare.csv"])}
    check(set(rows) == {"tcp_framed", "udp_mmsg", "udp_raw"} and all(r["reference"] == "unoptimized" for r in rows.values()), "the reference is unoptimized")
    check(close(float(rows["tcp_framed"]["ratio"]), 1.05) and rows["tcp_framed"]["within_noise"] == "yes", "1.05 is within a noise of 10 %")
    check(rows["udp_mmsg"]["within_noise"] == "no" and rows["udp_raw"]["within_noise"] == "no", "1.5 and 0.5 are not")
    page = files["swp.md"].decode()
    check("within noise" in page and "higher" in page and "lower" in page, "the page says within noise, higher, lower")
    files, _p, sw = sweep_of(base, "swp", bound=60.0)
    rows = {r["variant"]: r for r in csv_rows(files["swp.compare.csv"])}
    check(all(r["within_noise"] == "yes" for r in rows.values()), "a bound of 60 % takes in 1.5 and 0.5")
    files, _p, sw = sweep_of(base, "swp", reference="udp_mmsg")
    check(all(r["reference"] == "udp_mmsg" for r in csv_rows(files["swp.compare.csv"])), "--reference")


# ------------------------------------------------------------------------------------------------------- the noise bound
def noise_doc(reqresp=8.0, points=()):
    return {"schema": 1, "state": "synthetic test state", "source": "test", "method": "test",
            "classes": {"reqresp": {"bound_percent": reqresp}, "iops": {"bound_percent": 12.0}, "bulk": {"bound_percent": 6.0}},
            "points": list(points)}


def test_noise_bound(tmp):
    base = make(tmp)
    point(base, "swp", "unoptimized", 16, [100, 100, 100])
    point(base, "swp", "tcp_framed", 16, [105, 105, 105])      # 5 %
    point(base, "swp", "udp_mmsg", 16, [112, 112, 112])        # 12 %
    point(base, "swp", "udp_raw", 16, [130, 130, 130])         # 30 %
    point(base, "swp", "unoptimized", 256, [200, 200, 200])
    point(base, "swp", "tcp_framed", 256, [224, 224, 224])     # 12 %
    # no file: the sweep's own spread limit, said so
    files, _p, sw = sweep_of(base, "swp")
    rows = csv_rows(files["swp.compare.csv"])
    check(all(r["noise_bound_percent"] == "10" and "spread limit" in r["noise_bound_source"] for r in rows), "no noise file: the sweep's limit, named as such")
    check("no measured noise bound" in files["swp.md"].decode(), "and the page says it is not measured")
    # the class's bound, and a listed point's own bound on either side of a comparison
    n = nz.Noise(noise_doc(8.0, [{"sweep": "swp", "variant": "udp_mmsg", "value": "16", "bound_percent": 15.0},
                                  {"sweep": "swp", "variant": "unoptimized", "value": "256", "bound_percent": 13.0}]), "t")
    files, _p, sw = sweep_of(base, "swp", noise=n)
    rows = {(r["value"], r["variant"]): r for r in csv_rows(files["swp.compare.csv"])}
    check(rows[("16", "tcp_framed")]["within_noise"] == "yes" and rows[("16", "tcp_framed")]["noise_bound_percent"] == "8", "5 % is within the class bound of 8")
    check(rows[("16", "udp_mmsg")]["within_noise"] == "yes" and rows[("16", "udp_mmsg")]["noise_bound_percent"] == "15"
          and rows[("16", "udp_mmsg")]["noise_bound_source"] == "point udp_mmsg/16", "12 % is within the listed point's 15, which is named")
    check(rows[("16", "udp_raw")]["within_noise"] == "no" and rows[("16", "udp_raw")]["noise_bound_percent"] == "8", "30 % is not, and gets the class's bound")
    check(rows[("256", "tcp_framed")]["within_noise"] == "yes" and rows[("256", "tcp_framed")]["noise_bound_source"] == "point unoptimized/256",
          "the reference's listed point takes in 12 % (bound 13)")
    page = files["swp.md"].decode()
    check("synthetic test state" in page and "| bound |" in page and "15 %" in page, "the page names the state of the measurement and shows each bound")
    # --noise-bound overrides the file
    files, _p, sw = sweep_of(base, "swp", noise=n, bound=40.0)
    rows = csv_rows(files["swp.compare.csv"])
    check(all(r["noise_bound_percent"] == "40" and r["noise_bound_source"] == "--noise-bound" and r["within_noise"] == "yes" for r in rows),
          "--noise-bound overrides the measured bound")
    # a bound is a bound: exactly on it is within
    files, _p, sw = sweep_of(base, "swp", noise=nz.Noise(noise_doc(5.0), "t"))
    rows = {(r["value"], r["variant"]): r for r in csv_rows(files["swp.compare.csv"])}
    check(rows[("16", "tcp_framed")]["within_noise"] == "yes", "a ratio of exactly 1 + the bound is within")
    # command line: noise.json under --out is read, --noise names another, a bad file is a usage error
    out = os.path.join(tmp, "out")
    os.makedirs(out)
    runs = os.path.join(tmp, "runs-cli")
    shutil.copytree(base, runs)
    good = os.path.join(tmp, "noise-good.json")
    with open(good, "w") as f:
        json.dump(noise_doc(8.0), f)
    rc, _o, err = cli(runs, "--out", out, "--no-plots", "--noise", good)
    check(rc == 0 and csv_rows(read_bytes(os.path.join(out, "swp.compare.csv")))[0]["noise_bound_percent"] == "8", "--noise FILE: its bound is used: %s" % err)
    shutil.copy(good, os.path.join(out, "noise.json"))
    rc, _o, err = cli(runs, "--out", out, "--no-plots", "--check", "--noise", good)
    check(rc == 0, "--check with the same file agrees: %s" % err)
    with open(os.path.join(out, "noise.json"), "w") as f:
        json.dump(noise_doc(25.0), f)
    rc, _o, err = cli(runs, "--out", out, "--no-plots")
    check(rc == 0 and csv_rows(read_bytes(os.path.join(out, "swp.compare.csv")))[0]["noise_bound_percent"] == "25", "noise.json under --out is the default")
    for text, word in (("{", "not JSON"), (json.dumps(dict(noise_doc(), schema=9)), "schema")):
        with open(os.path.join(out, "noise.json"), "w") as f:
            f.write(text)
        rc, _o, err = cli(runs, "--out", out, "--no-plots")
        check(rc == 2 and word in err, "a noise file that is not valid is a usage error (%s): exit %d %s" % (word, rc, err))
    rc, _o, err = cli(runs, "--out", out, "--no-plots", "--noise", os.path.join(tmp, "absent.json"))
    check(rc == 2, "--noise with a file that is not there is a usage error")
    # the committed fixture's file is valid and is what the fixtures' pages cite
    n = nz.load(os.path.join(FIXTURE_RESULTS, "noise.json"))
    check(n.state in read_bytes(os.path.join(FIXTURE_RESULTS, "reqresp_loss.md")).decode(), "the fixtures' pages name the state of the committed noise file")


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


# ---------------------------------------------------------------------------------------------------------- determinism
def tree(path):
    out = {}
    for d, _s, fs in os.walk(path):
        for f in fs:
            p = os.path.join(d, f)
            with open(p, "rb") as fh:
                out[os.path.relpath(p, path)] = fh.read()
    return out


def test_determinism(tmp):
    a, b = os.path.join(tmp, "a"), os.path.join(tmp, "b")
    args = [FIXTURE_RUNS, "--orientation"]
    rc1, _o, _e = cli(*args, "--out", a)
    rc2, _o, _e = cli(*args, "--out", b)
    check(rc1 == 0 and rc2 == 0, "the fixtures report without damage")
    ta, tb = tree(a), tree(b)
    check(ta == tb and len(ta) > 40, "two reports of the same runs are byte for byte the same (%d files)" % len(ta))
    rc, out, err = cli(*args, "--out", a, "--check")
    check(rc == 0, "--check of what was just written: exit %d %s" % (rc, err))
    # the order the folders were made in, and the folder they are in, do not matter
    moved = os.path.join(tmp, "moved")
    shutil.copytree(FIXTURE_RUNS, moved)
    rc, _o, err = cli(moved, "--orientation", "--out", a, "--check")
    check(rc == 0, "the same runs from another folder: the same files: %s" % err)
    # a changed file, a missing file, a stale file
    path = os.path.join(a, "reqresp_loss.csv")
    with open(path, "ab") as f:
        f.write(b"x\n")
    rc, _o, err = cli(*args, "--out", a, "--check")
    check(rc == 1 and "reqresp_loss.csv: differs" in err, "--check finds a changed table")
    os.remove(path)
    rc, _o, err = cli(*args, "--out", a, "--check")
    check(rc == 1 and "reqresp_loss.csv: missing" in err, "--check finds a missing table")
    rc, _o, _e = cli(*args, "--out", a)
    check(rc == 0, "written again")
    with open(os.path.join(a, report.MANIFEST), "a") as f:
        f.write("old-page.md\n")
    rc, _o, err = cli(*args, "--out", a, "--check")
    check(rc == 1 and "old-page.md" in err, "--check finds a file an earlier report wrote and this one does not")
    with open(os.path.join(a, "old-page.md"), "w") as f:
        f.write("stale\n")
    rc, _o, _e = cli(*args, "--out", a)
    check(rc == 0 and not os.path.exists(os.path.join(a, "old-page.md")), "writing removes the file of an earlier report")
    # a run that changes changes the report
    victim = None
    for d, _s, fs in os.walk(moved):
        if "run.json" in fs and "reqresp_loss" in d:
            victim = os.path.join(d, "run.json")
            break
    with open(victim) as f:
        rec = json.load(f)
    rec["peers"][1]["summary"]["msgs_per_s"] *= 1.5
    with open(victim, "w") as f:
        json.dump(rec, f)
    rc, _o, err = cli(moved, "--orientation", "--out", a, "--check")
    check(rc == 1 and "reqresp_loss.csv: differs" in err, "a changed run changes the tables")
    # the picture and its source
    svg_path = os.path.join(a, "plots", "reqresp_loss.throughput.svg")
    with open(svg_path, "rb") as f:
        svg = f.read()
    st = plots.stamp_of(svg)
    with open(os.path.join(a, "plots", "reqresp_loss.throughput.plot.json"), "rb") as f:
        src = f.read()
    check(st is not None and st[0] == "reqresp_loss.throughput.plot.json" and st[1] == plots.source_hash(src), "the picture is stamped with the hash of its source")
    if HAVE_MPL:
        check(st[2] == plots.renderer_version(), "and with the renderer")
    for rel in sorted(k for k in ta if k.endswith(".svg")):
        s = plots.stamp_of(ta[rel])
        check(s is not None and s[1] == plots.source_hash(ta[rel[:-4] + ".plot.json"]), "%s: stamp matches its source" % rel)
    # without matplotlib the check still compares the stamp with the source: a source edited after the picture is found
    files, _p, _s = report.generate(FIXTURE_RUNS, True, None, None, None, True, False)
    bad = report.check(a, files, False)
    check(not [x for x in bad if "stamped" in x], "the stamp check passes on a consistent set")
    with open(os.path.join(a, "plots", "reqresp_loss.throughput.plot.json"), "ab") as f:
        f.write(b" \n")
    files2 = dict(files)
    with open(os.path.join(a, "plots", "reqresp_loss.throughput.plot.json"), "rb") as f:
        files2["plots/reqresp_loss.throughput.plot.json"] = f.read()
    bad = report.check(a, files2, False)
    check(any("reqresp_loss.throughput.svg: not stamped" in x for x in bad), "a source changed after its picture was drawn is found: %r" % bad[:3])


def test_fixtures_current():
    check(subprocess.run([sys.executable, os.path.join(HERE, "make_report_fixtures.py"), "--check"], capture_output=True).returncode == 0,
          "tests/bench/fixtures/runs is what make_report_fixtures.py makes")


# ----------------------------------------------------------------------------------------------------------- structure
def test_classes_and_pages(tmp):
    out = os.path.join(tmp, "o")
    rc, _o, err = cli(FIXTURE_RUNS, "--orientation", "--out", out)
    check(rc == 0, "report of the fixtures: %s" % err)
    pages = {k: v.decode() for k, v in tree(out).items() if k.endswith(".md")}
    classes = {}
    for k in tree(out):
        if k.endswith(".csv") and not k.endswith((".runs.csv", ".compare.csv")):
            classes[k[:-4]] = csv_rows(tree(out)[k])[0]["class"]
    check(set(classes.values()) == {"reqresp", "iops", "bulk"}, "the fixtures have the three classes")
    for klass in ("reqresp", "iops", "bulk"):
        page = pages["class-%s.md" % klass]
        mine = {s for s, c in classes.items() if c == klass}
        others = set(classes) - mine
        check(all("## %s\n" % s in page for s in mine), "class-%s.md holds its sweeps" % klass)
        check(not any(("## %s\n" % s) in page for s in others), "class-%s.md holds no sweep of another class" % klass)
        check("`%s`" % ag.PRIMARY[klass] in page, "class-%s.md names its primary metric" % klass)
    for k, v in tree(out).items():
        if k.endswith(".plot.json"):
            spec = json.loads(v)
            check(spec["class"] == classes[spec["sweep"]], "%s: one class" % k)
            if spec["kind"] == "throughput":
                want = {"reqresp": "requests per second", "iops": "messages per second", "bulk": "payload GB/s"}[spec["class"]]
                check(spec["ylabel"] == want, "%s: the axis is the class's: %s" % (k, spec["ylabel"]))
    for name, page in pages.items():
        h2 = [ln for ln in page.splitlines() if ln.startswith("## ")]
        check(h2 and h2[0] == "## Environment fingerprint", "%s: the fingerprint block comes first" % name)
        check("| kernel |" in page.split("## ", 2)[1], "%s: and holds the kernel" % name)
    values = [r["value"] for r in csv_rows(tree(out)["cores_iops.csv"]) if r["variant"] == "unoptimized"]
    check(values == ["1", "2", "4", "unrestricted"], "values in order: numbers, then words: %r" % values)
    rtt_values = [r["value"] for r in csv_rows(tree(out)["reqresp_rtt.csv"]) if r["variant"] == "unoptimized"]
    check(rtt_values == ["native", "0.001", "0.01"], "native first: %r" % rtt_values)
    kinds = sorted(k.split(".")[1] for k in tree(out) if k.startswith("plots/reqresp_loss.") and k.endswith(".plot.json"))
    check(kinds == ["cpu", "latency", "loss", "throughput"], "loss has its plot: %r" % kinds)
    kinds = sorted(k.split(".")[1] for k in tree(out) if k.startswith("plots/reqresp_rtt.") and k.endswith(".plot.json"))
    check(kinds == ["cpu", "latency", "rtt", "throughput"], "rtt has its plot: %r" % kinds)
    kinds = sorted(k.split(".")[1] for k in tree(out) if k.startswith("plots/msgsize_bulk.") and k.endswith(".plot.json"))
    check(kinds == ["cpu", "throughput"], "no round trips in a bulk sweep, no latency plot: %r" % kinds)
    loss = json.loads(tree(out)["plots/reqresp_loss.loss.plot.json"])
    check(all(abs(sr["points"][0][1] - 100.0) < 1e-9 for sr in loss["series"]), "the loss plot is 100 % at the lowest loss")
    check(loss["xscale"] == "symlog", "zero loss among the values: symlog")
    # results mode: the bulk fixture (balanced profile) has no numbers
    out2 = os.path.join(tmp, "o2")
    rc, _o, err = cli(FIXTURE_RUNS, "--out", out2)
    rows = csv_rows(tree(out2)["msgsize_bulk.csv"])
    check(all(r["status"] == "no numbers" and r["runs_used"] == "0" for r in rows), "results mode: the orientation-only sweep has no numbers")
    check("msgsize_bulk.throughput" not in " ".join(tree(out2)), "and no plot")
    check("ORIENTATION ONLY" not in tree(out2)["reqresp_loss.md"].decode(), "and the results sweeps do not say it")


def test_schemas():
    with open(os.path.join(ROOT, "docs", "peer-summary-schema.json")) as f:
        summary = json.load(f)["properties"]
    missing = [k for k in ag.SUMMARY_FIELDS if k not in summary]
    check(not missing, "fields the report reads of a summary exist in the summary schema: %r" % missing)
    with open(os.path.join(ROOT, "docs", "run-schema.json")) as f:
        bench = json.load(f)["properties"]["bench"]
    missing = [k for k in ag.BENCH_FIELDS if k not in bench["properties"]]
    check(not missing, "fields the report reads of the bench section exist in the record schema: %r" % missing)
    rid, b, rec = fx.run_record("s", "reqresp", "unoptimized", "outstanding", 1, 1, 1.0, 4096, (1, 1, 1), 1.0)
    check(set(b) == set(bench["required"]) or set(bench["required"]) <= set(b), "the fixture's bench section has the required fields: %r" % (set(bench["required"]) - set(b)))
    with open(os.path.join(ROOT, "docs", "run-schema.json")) as f:
        top = json.load(f)
    check(set(top["required"]) - {"series"} <= set(rec), "and the record its required sections")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        def sub(name):
            d = os.path.join(tmp, name)
            os.makedirs(d)
            return d
        test_statistics()
        test_point_numbers(sub("t1"))
        test_exclusions(sub("t2"))
        test_orientation(sub("t3"))
        test_damage(sub("t4"))
        test_zero_rate(sub("t4a"))
        test_profile_folder(sub("t4b"))
        test_comparison(sub("t5"))
        test_noise_bound(sub("t5b"))
        test_determinism(sub("t6"))
        test_classes_and_pages(sub("t7"))
        test_fixtures_current()
        test_schemas()
    if not HAVE_MPL:
        print("test_report: matplotlib is absent: the rendering of the pictures was not tested (tools/requirements.txt)")
    if failures:
        print("test_report: %d FAILED" % len(failures))
        return 1
    print("test_report: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
