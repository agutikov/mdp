#!/usr/bin/env python3
"""test_noise.py: the noise bound of tools/bench/noise.py and its reader tools/bench/lib/noisebound.py. Counts and arithmetic only: no timing.

  * the class bound is the nearest-rank 95th percentile of the spreads of the class's points, rounded up, worked out by hand on
    synthetic runs whose spreads are known; a point above it is listed with its own bound; a point of fewer than 3 repeats is not in it
  * the drifts between takes enter the bound; the confirming takes do not: their differences are counted, the one above its bound is named
  * the file reads back; a missing class, a bound that is not a number, a point listed twice and an unknown class are each refused
  * the bound a comparison gets: the class's, or the larger of a listed point's
  * the committed results/noise.json (when the results are committed) is a valid file with a bound for every class
  * ceilings.py reads the runs the reports leave out (iperf2's flags) and none that has another flag or a failed verdict;
  * the command line writes the file and --check finds it the same, or changed
  * extras.py counts the runs as ceilings.py does, and its rate of a point is the report's median of the same runs
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, HERE)
import make_report_fixtures as fx  # noqa: E402
import ceilings  # noqa: E402
import extras  # noqa: E402
import noise as noise_tool  # noqa: E402
from lib import aggregate as ag  # noqa: E402
from lib import noisebound as nz  # noqa: E402

NOISE_PY = os.path.join(ROOT, "tools", "bench", "noise.py")
failures = []
SWEEPS = {"swp_reqresp": ("reqresp", "outstanding"), "swp_iops": ("iops", "size"), "swp_bulk": ("bulk", "size")}


def vt(sweep, i):
    """The text of a value, as the report writes it (a size is in bytes)."""
    return ag.value_text(SWEEPS[sweep][1], i)


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAIL: " + what)


def write_point(base, sweep, value, rates, variant="unoptimized"):
    klass, param = SWEEPS[sweep]
    for i, rate in enumerate(rates, 1):
        rid, b, rec = fx.run_record(sweep, klass, variant, param, value, i, rate, 4096, (100.0, 200.0, 300.0), 1000.0)
        fx.write_run(base, sweep, rid, b, rec)


def write_take(base, shift=None):
    """Twenty points per class; point i has repeats 100 x4 and 100 + i: median 100, spread i % (i = 1 .. 20). `shift`: {(sweep, i): percent}
    moves every repeat of a point (its median, not its spread). One more point of each class has two repeats: it is not in the bound."""
    shift = shift or {}
    for sweep in SWEEPS:
        for i in range(1, 21):
            f = 1 + shift.get((sweep, i), 0) / 100
            write_point(base, sweep, i, [100 * f] * 4 + [(100 + i) * f])
        write_point(base, sweep, 99, [100, 300])


def test_derive(tmp):
    a, b, c = (os.path.join(tmp, n) for n in "abc")
    write_take(a)
    write_take(b, {("swp_iops", 3): 25.0, ("swp_bulk", 5): 2.0})
    write_take(c, {("swp_reqresp", 7): 3.0, ("swp_bulk", 20): 30.0})
    ta, tb, tc = noise_tool.read_take(a), noise_tool.read_take(b), noise_tool.read_take(c)
    check(len(ta) == 60 and len(tb) == 60, "a point of two repeats is not read (60 of 63 per take): %d, %d" % (len(ta), len(tb)))
    one = noise_tool.derive([ta], [], "state", "source")
    for k in nz.CLASSES:
        cl = one["classes"][k]
        check(cl["bound_percent"] == 19.0 and cl["points"] == 20 and cl["drifts"] == 0, "%s: nearest rank 95th of the spreads 1..20 is 19: %r" % (k, cl))
        check(cl["spread_max_percent"] == 20.0 and cl["spread_median_percent"] == 10.5, "%s: largest spread 20, median 10.5: %r" % (k, cl))
        check(0 < cl["cv_median_percent"] < cl["cv_max_percent"], "%s: the CV is read" % k)
    listed = {(p["sweep"], p["value"]): p for p in one["points"]}
    check(set(listed) == {(s, vt(s, 20)) for s in SWEEPS}, "only the point of spread 20 is above 19: %r" % sorted(listed))
    check(all(p["bound_percent"] == 20.0 for p in one["points"]), "its own bound is its spread")
    check(one["confirmation"]["pairs"] == 0, "nothing to confirm")
    # two takes: the drifts enter the bound. One point of iops moved 25 %: the 95th percentile of 20 drifts (one of 25, the rest 0 but the
    # bulk's 2) is the second largest; with 20 drifts of which one is 25 it is 0 or 2: the class bound stays 19 and that point is listed.
    two = noise_tool.derive([ta, tb], [], "state", "source")
    ci = two["classes"]["iops"]
    check(ci["drifts"] == 20 and ci["drift_max_percent"] == 25.0 and ci["bound_percent"] == 19.0, "iops: 20 drifts, the largest 25, bound still 19: %r" % ci)
    cb = two["classes"]["bulk"]
    check(cb["drift_max_percent"] == 2.0 and cb["bound_percent"] == 19.0, "bulk: a drift of 2 does not move the bound: %r" % cb)
    own = {(p["sweep"], p["value"]): p["bound_percent"] for p in two["points"]}
    check(own[("swp_iops", vt("swp_iops", 3))] == 25.0, "the drifted point is listed with its drift as its bound: %r" % own)
    # a class whose drifts are many and large: the bound follows them (every point of reqresp moves 30 % in the later take)
    d = os.path.join(tmp, "d")
    write_take(d, {("swp_reqresp", i): 30.0 for i in range(1, 21)})
    big = noise_tool.derive([ta, noise_tool.read_take(d)], [], "state", "source")["classes"]["reqresp"]
    check(big["drift_p95_percent"] == 30.0 and big["bound_percent"] == 30.0, "the drifts' 95th percentile sets the bound (30): %r" % big)
    # the confirming take: not in the bound; its drifts are counted against the bound of each point
    three = noise_tool.derive([ta, tb], [tc], "state", "source")
    cf = three["confirmation"]
    check(cf["takes"] == 1 and cf["pairs"] == 60 and cf["within_bound"] == 59 and len(cf["exceeding"]) == 1, "one confirming take: 59 of 60 within: %r" % cf)
    ex = cf["exceeding"][0]
    check((ex["sweep"], ex["value"]) == ("swp_bulk", vt("swp_bulk", 20)) and abs(ex["difference_percent"] - 30.0) < 1e-6 and ex["bound_percent"] == 20.0,
          "the point that moved 30 %% in the confirming take (its own bound 20) is named: %r" % ex)
    check(three["classes"] == two["classes"] and three["points"] == two["points"], "the confirming take changes neither the bounds nor the list")
    # a point given by hand: listed with its bound, marked given; where the runs also list it the larger bound counts
    g = noise_tool.derive([ta, tb], [], "state", "source", [{"sweep": "swp_reqresp", "variant": "unoptimized", "value": "4", "bound_percent": 9.0, "note": "by name", "given": True},
                                                         {"sweep": "swp_iops", "variant": "unoptimized", "value": vt("swp_iops", 3), "bound_percent": 40.0, "note": "by name", "given": True}])
    gown = {(p["sweep"], p["value"]): p for p in g["points"]}
    check(gown[("swp_reqresp", "4")]["bound_percent"] == 9.0 and gown[("swp_reqresp", "4")].get("given") is True, "a point given by hand is listed with its bound")
    check(gown[("swp_iops", vt("swp_iops", 3))]["bound_percent"] == 40.0 and "by name" in gown[("swp_iops", vt("swp_iops", 3))]["note"], "where the runs list it too the larger bound counts")
    return two


def test_reader(doc):
    n = nz.Noise(doc, "x")
    check(n.bound("s", "iops", "tcp_framed", "unoptimized", "64B") == (19.0, "class iops"), "an unlisted point gets its class's bound")
    check(n.bound("swp_iops", "iops", "tcp_framed", "unoptimized", "20B")[0] == 20.0, "the reference side of a listed point counts")
    check(n.bound("swp_iops", "iops", "unoptimized", "tcp_framed", "20B") == (20.0, "point unoptimized/20B"), "so does the variant's")
    check(n.bound("swp_iops", "iops", "unoptimized", "tcp_framed", "19B")[0] == 19.0, "another value of the same sweep does not")

    def bad(mutate, word):
        d = json.loads(json.dumps(doc))
        mutate(d)
        try:
            nz.Noise(d, "x")
        except nz.NoiseError as e:
            check(word in str(e), "refused with %r in the message: %s" % (word, e))
            return
        check(False, "accepted a file with %s" % word)
    bad(lambda d: d["classes"].pop("bulk"), "bulk is missing")
    bad(lambda d: d["classes"]["iops"].update(bound_percent="ten"), "bound_percent")
    bad(lambda d: d["classes"]["iops"].update(bound_percent=-1), "bound_percent")
    bad(lambda d: d["classes"].update(other={"bound_percent": 3}), "not a class")
    bad(lambda d: d["points"].append(dict(d["points"][0])), "listed twice")
    bad(lambda d: d.update(schema=2), "schema")
    bad(lambda d: d.update(method=""), "method")


def test_cli(tmp, doc):
    a = os.path.join(tmp, "cli-a")
    write_take(a)
    out = os.path.join(tmp, "noise.json")

    def run(*args):
        return subprocess.run([sys.executable, NOISE_PY] + list(args), capture_output=True, text=True)
    r = run(a, "--out", out)
    check(r.returncode == 2 and "--state" in r.stderr, "--out needs the state and the source")
    r = run(a, "--out", out, "--state", "s", "--source", "c")
    check(r.returncode == 0 and os.path.exists(out), "writes the file")
    nz.load(out)
    r = run(a, "--out", out, "--state", "s", "--source", "c", "--check")
    check(r.returncode == 0 and "ok" in r.stdout, "--check: the same runs give the same file")
    with open(out, "a") as f:
        f.write(" ")
    r = run(a, "--out", out, "--state", "s", "--source", "c", "--check")
    check(r.returncode == 1 and "differs" in r.stdout, "--check: a changed file differs")
    # --sweeps restricts the first take: a take directory that holds more sweeps than the bound is for (the suite's data directory)
    wide = os.path.join(tmp, "cli-wide")
    write_take(wide)
    extra_rates = [100.0, 100.0, 100.0, 100.0, 180.0]          # a sweep of the bound's class with a spread of 80 %
    klass, param = SWEEPS["swp_iops"]
    for i, rate in enumerate(extra_rates, 1):
        rid, b, rec = fx.run_record("loss_like", klass, "unoptimized", param, 1, i, rate, 4096, (100.0, 200.0, 300.0), 1000.0)
        fx.write_run(wide, "loss_like", rid, b, rec)
    both = noise_tool.derive([noise_tool.read_take(wide)], [], "s", "c")["classes"]["iops"]
    only = noise_tool.derive([noise_tool.read_take(wide, {"swp_reqresp", "swp_iops", "swp_bulk"})], [], "s", "c")["classes"]["iops"]
    check(both["spread_max_percent"] == 80.0 and only["spread_max_percent"] == 20.0 and only["bound_percent"] == 19.0,
          "the sweep outside --sweeps leaves the bound alone: %r, %r" % (both, only))
    r = run(wide, "--sweeps", "swp_reqresp,swp_iops,swp_bulk", "--out", out, "--state", "s", "--source", "c")
    check(r.returncode == 0 and nz.load(out).classes["iops"] == 19.0, "--sweeps on the command line: the bound is 19 without the other sweep")
    r = run(a, "--point", "swp:unoptimized:1:x:note")
    check(r.returncode == 2 and "--point" in r.stderr, "a point that is not SWEEP:VARIANT:VALUE:PERCENT:NOTE is a usage error")
    r = run(os.path.join(tmp, "absent"))
    check(r.returncode == 2, "a folder that is not there is a usage error")


def test_ceilings(tmp):
    """ceilings.py counts a run whose only flags are the power state and a collector that could not take its figure."""
    base = os.path.join(tmp, "ceil")
    klass, param = SWEEPS["swp_iops"]
    cm = ("collector_missing", "collectors", "stability unavailable")
    rates = [100.0, 102.0, 98.0, 101.0, 99.0]
    for i, rate in enumerate(rates, 1):          # iperf: a flag that the reports leave out, counted here
        rid, b, rec = fx.run_record("swp_iops", klass, "iperf_tcp", param, 64, i, rate, 64, (1.0, 2.0, 3.0), 1000.0, flags=[cm], performance=False)
        fx.write_run(base, "swp_iops", rid, b, rec)
    for i, rate in enumerate(rates, 1):          # a neighbour on the CPUs, a failed verdict: not counted
        flags = [("noisy_neighbour", "environment", "other work")] if i == 1 else []
        rid, b, rec = fx.run_record("swp_iops", klass, "tcp_framed", param, 64, i, rate, 64, (1.0, 2.0, 3.0), 1000.0, flags=flags,
                                    failed=["integrity"] if i == 2 else [], performance=False)
        fx.write_run(base, "swp_iops", rid, b, rec)
    pts = ceilings.points(base, "swp_iops")
    byv = {k[0]: p for k, p in pts.items()}
    check(len(byv["iperf_tcp"]["runs"]) == 5 and byv["iperf_tcp"]["read"] == 5, "iperf2: five runs counted although every one has a flag")
    check(len(byv["tcp_framed"]["runs"]) == 3 and byv["tcp_framed"]["read"] == 5, "a neighbour and a failed verdict are not counted: %d of 5" % len(byv["tcp_framed"]["runs"]))
    text = "\n".join(ceilings.table(base, "swp_iops", None))
    check("| 64B | iperf_tcp | 5 / 5 | 100 | 98 .. 102 | 4.0 % |" in text and "| 64B | tcp_framed | 3 / 5 | 99 | 98 .. 101 | 3.0 % |" in text, "the table: median, range, spread: %s" % text)


def test_extras(tmp):
    """extras.py: the same runs are counted as in ceilings.py, the rate of a point is the median the report prints, a figure the records lack is `-`."""
    base = os.path.join(tmp, "extras")
    klass, param = SWEEPS["swp_iops"]
    rates = [100.0, 102.0, 98.0, 101.0, 99.0]
    for i, rate in enumerate(rates, 1):
        flags = [("noisy_neighbour", "environment", "other work")] if i == 1 else []
        rid, b, rec = fx.run_record("swp_iops", klass, "tcp_framed", param, 64, i, rate, 64, (1.0, 2.0, 3.0), 1000.0, flags=flags, performance=False)
        fx.write_run(base, "swp_iops", rid, b, rec)
    text = "\n".join(extras.table(base, "swp_iops", None))
    counted = [r for r in rates[1:]]
    med = sorted(counted)[len(counted) // 2 - 1:len(counted) // 2 + 1]
    expect = "%.6g" % ((med[0] + med[1]) / 2)
    check("| 64B | tcp_framed | 4 | %s |" % expect in text, "the rate is the median of the four counted runs (%s): %s" % (expect, text))
    check(text.count("| - |") >= 3, "datagrams, confirmation bytes and retransmissions of a run with no library counters are '-': %s" % text)
    pts = ag.aggregate([r for r in ag.read_sweep(base, "swp_iops", True) if r["kind"] == "used"])
    med_report = [p["stats"]["messages_per_s"]["median"] for p in pts.values()][0]
    check("%.6g" % med_report == expect, "the report's median %.6g and extras' %s are one number" % (med_report, expect))


def test_calibrations(tmp):
    base = os.path.join(tmp, "calib", "swp_load", "_calibration")
    for variant, value, ref in (("unoptimized", "10.0", 100.0), ("unoptimized", "overload", 110.0), ("unoptimized", "50.0", 105.0), ("tcp_framed", "10.0", 1000.0)):
        d = os.path.join(base, "%s.offered_load=%s.r1.0123456789" % (variant, value))
        os.makedirs(d)
        with open(os.path.join(d, "calibration.json"), "w") as f:
            json.dump({"reference_messages_per_s": ref}, f)
    cal = ceilings.calibrations(os.path.join(tmp, "calib"), "swp_load")
    check(sorted(v for v, _r in cal["unoptimized"]) == ["10.0", "50.0", "overload"] and cal["tcp_framed"] == [("10.0", 1000.0)], "the calibrations are read by variant and value: %r" % cal)
    text = "\n".join(ceilings.calibration_table(os.path.join(tmp, "calib"), "swp_load"))
    check("| unoptimized | 3 | 105 | 100 .. 110 | 9.5 % | 10.0: 100, 50.0: 105, overload: 110 |" in text, "median, range and the values in order: %s" % text)


def test_committed():
    path = os.path.join(ROOT, "results", "noise.json")
    if not os.path.exists(path):
        return
    try:
        n = nz.load(path)
    except nz.NoiseError as e:
        check(False, "the committed noise file is valid: %s" % e)
        return
    check(set(n.classes) == set(nz.CLASSES), "the committed noise file has a bound for every class")


def main():
    test_committed()
    with tempfile.TemporaryDirectory() as tmp:
        doc = test_derive(tmp)
        test_reader(doc)
        test_cli(tmp, doc)
        test_ceilings(tmp)
        test_extras(tmp)
        test_calibrations(tmp)
    if failures:
        print("test_noise: %d FAILED" % len(failures))
        return 1
    print("test_noise: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
