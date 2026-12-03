#!/usr/bin/env python3
"""test_overload_tools.py: tools/bench/overload.py on synthetic run records worked out by hand, and the fairness sweep's plan. Counts only: no timing.

  * the knee of a curve: the corrected p99 above three times the lowest load's, or the achieved rate below 0.97 of the offered
  * a one-way record takes its corrected figure from the sender's confirmation time and its send-time figure from the receiver
  * the jain index of known shares (equal: 1; one takes all: 1/n; 3 and 1: 0.8)
  * the figures of a record: offered rate = calibrated rate x percentage x sources, the corrected percentiles taken only where the source
    recorded them, the peaks of the verdict series, a failed verdict named with its process
  * the plan of the fairness sweep gives every requester the same percentage of its own calibrated rate
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import overload  # noqa: E402

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what)


def source(rate, corrected=True, lag_us=2000, drain=0.5, rate_spec="150%"):
    s = {"role": "both", "msgs_per_s": rate, "rate_spec": rate_spec, "rtt_count": 10, "rtt_us_p50": 1000, "rtt_us_p99": 3000, "rtt_us_p999": 4000, "rtt_us_max": 5000,
         "rtt_intended_count": 10 if corrected else 0, "rtt_intended_us_p50": 2000 if corrected else 0, "rtt_intended_us_p99": 9000 if corrected else 0,
         "rtt_intended_us_p999": 9500 if corrected else 0, "rtt_intended_us_max": 12000 if corrected else 0, "schedule_lag_max_us": lag_us,
         "late_sends": 7, "send_queue_full_retries": 3, "requests_timed_out": 0, "drain_s": drain, "drain_completed": True,
         "stats": {"counters": {"rx_queue_full": 4}}}
    return s


def record(rates, variant="unoptimized", value="overload", pct=150, ref=1000.0, counts=None, corrected=True, failed=None):
    series = [{"rss_bytes": 10 * 1048576, "pending_transmissions": 5}, {"rss_bytes": 30 * 1048576, "pending_transmissions": 40},
              {"rss_bytes": 20 * 1048576, "pending_transmissions": 0}]
    peers = []
    for i, r in enumerate(rates):
        name = "req" if len(rates) == 1 else "req%d" % (i + 1)
        verd = {"evidence": {"series": series}, "verdicts": {"bounded_memory": {"status": "fail" if failed else "pass"}}}
        peers.append({"name": name, "summary": source(r, corrected, rate_spec="%g%%" % pct), "verdicts": verd})
    counts = counts or [int(r) * 10 for r in rates]
    peers.append({"name": "resp", "summary": {"sources": [{"received": c} for c in counts], "stats": {"counters": {"rx_queue_full": 2}}},
                  "verdicts": {"evidence": {"series": [{"rss_bytes": 8 * 1048576}, {"rss_bytes": 9 * 1048576}]}, "verdicts": {}}})
    return {"peers": peers, "bench": {"variant": variant, "value": value, "class": "reqresp", "reference_messages_per_s": ref}}


def test_jain():
    check(abs(overload.jain([5, 5, 5, 5]) - 1.0) < 1e-12, "equal shares are 1")
    check(abs(overload.jain([4, 0, 0, 0]) - 0.25) < 1e-12, "one takes all is 1/n")
    check(abs(overload.jain([3, 1]) - 0.8) < 1e-12, "3 and 1: 16 / (2 x 10) = 0.8")
    check(overload.jain([0, 0]) is None, "no share, no index")


def test_figures():
    f = overload.figures(record([1400.0, 1600.0], ref=1000.0, counts=[14, 16]))
    check(abs(f["offered"] - 3000.0) < 1e-9, "offered: 1000 x 150 %% x 2 sources = 3000: %r" % f["offered"])
    check(abs(f["achieved"] - 3000.0) < 1e-9 and abs(f["ratio"] - 1.0) < 1e-9, "achieved is the sum of the sources' rates: %r" % f)
    check(f["c99"] == 9.0 and f["r99"] == 3.0 and f["cmax"] == 12.0, "milliseconds from microseconds: %r" % ((f["c99"], f["r99"], f["cmax"]),))
    check(f["late"] == 14 and f["qretry"] == 6 and abs(f["lag"] - 2.0) < 1e-12, "late sends and retries add over the sources, the lag is the worst: %r" % f)
    check(f["pending"] == 40 and f["rss_req"] == (30.0, 20.0) and f["rss_resp"] == (9.0, 9.0), "peaks and last values of the verdict series: %r" % ((f["pending"], f["rss_req"], f["rss_resp"]),))
    check(f["rxq"] == 2 + 4 + 4, "rx_queue_full over every process: %r" % f["rxq"])
    check(f["failed"] == [], "no failed verdict")
    check(f["per_source_rate"] == [1400.0, 1600.0] and f["per_source_rx"] == [14, 16], "the fairness table reads the sources' own rates and the responder's counts: %r" % f)
    check(abs(overload.jain(f["per_source_rate"]) - 9000000 / (2 * 4520000)) < 1e-12, "jain of 1400 and 1600: 3000^2 / (2 x 4 520 000)")
    f = overload.figures(record([100.0], variant="tcp_framed", value=50, pct=50, corrected=False, failed=True))
    check(f["c50"] is None and f["r50"] == 1.0, "a source with no corrected histogram gives none, the send-time one stays: %r" % f)
    check(abs(f["offered"] - 500.0) < 1e-9, "50 %% of 1000 for one source: %r" % f["offered"])
    check(f["pending"] is None, "a baseline has no library queue")
    rec = record([100.0, 100.0], variant="tcp_framed", value=2, corrected=False)
    for p in rec["peers"][:2]:
        p["summary"]["rate_spec"] = "700msg/s"
    check(overload.figures(rec)["offered"] == 1400.0, "a baseline's rate is in messages per second per source: %r" % overload.figures(rec)["offered"])
    rec = record([100.0], variant="iperf_udp", value=50)
    rec["peers"][0]["summary"].update({"rate_spec": "8192000bps", "size_spec": "1024"})
    check(overload.figures(rec)["offered"] == 1000.0, "iperf2: 8 192 000 bit/s of 1024 B messages is 1000 messages/s: %r" % overload.figures(rec)["offered"])
    check(f["failed"] == ["req/bounded_memory"], "the failed verdict is named with its process: %r" % f["failed"])


def test_knee():
    rows = [(10, 1.0, 2.0), (50, 1.0, 3.0), (90, 1.0, 7.0), (100, 0.96, 400.0)]
    check(overload.knee(rows) == (90, "corrected p99 7 ms, 3.5 times that of the lowest load"), "p99 3.5 times the first: the knee: %r" % (overload.knee(rows),))
    check(overload.knee(rows[:2]) is None, "no knee while neither moves")
    check(overload.knee([(10, 1.0, None), (100, 0.99, None), ("overload", 0.66, None)]) == ("overload", "achieved 0.66 of offered"), "a baseline without corrected latency: the achieved rate decides")
    check(overload.knee([(10, 1.0, 2.0), (50, 0.9, 2.0)])[0] == 50, "below 0.97 of the offered is a knee")


def test_oneway():
    rec = record([1000.0], variant="unoptimized", value=100, ref=1000.0)
    rec["bench"]["class"] = "iops"
    req = rec["peers"][0]["summary"]
    req.update({"confirm_intended_count": 5, "confirm_intended_us_p50": 3000, "confirm_intended_us_p99": 4000, "confirm_intended_us_p999": 4500, "confirm_intended_us_max": 6000})
    rec["peers"][-1]["summary"].update({"role": "receiver", "oneway_count": 5, "oneway_us_p50": 700, "oneway_us_p99": 800, "oneway_us_p999": 900, "oneway_us_max": 1000})
    f = overload.figures(rec)
    check(f["c50"] == 3.0 and f["cmax"] == 6.0, "one-way: the corrected figure is the sender's confirmation time from the intended send: %r" % ((f["c50"], f["cmax"]),))
    check(f["r50"] == 0.7 and f["rmax"] == 1.0, "one-way: the send-time figure is the receiver's one-way time: %r" % ((f["r50"], f["rmax"]),))
    rec["peers"][0]["summary"]["confirm_intended_count"] = 0
    check(overload.figures(rec)["c50"] is None, "no corrected sample, no figure")


def test_fairness_plan():
    import plan
    import sweep as sw
    runs = plan.expand(sw.load(os.path.join(ROOT, "tools", "bench", "sweeps", "reqresp_fairness_overload.toml")))
    check(len(runs) == 2 * 4 * 5, "two variants, four counts, five repeats planned: %d" % len(runs))
    for run in runs:
        reqs = [p for p in run["processes"] if p["name"].startswith("req")]
        check(len(reqs) == run["vary"]["peers"], "one requester per peer: %s" % run["vary"])
        if run["variant"] == "unoptimized":
            rates = {a[a.index("--rate") + 1] for p in reqs for a in [p["argv"]]}
            check(rates == {"150%"}, "every requester has the same percentage of its own calibrated rate: %r" % rates)


def main():
    test_jain()
    test_figures()
    test_knee()
    test_oneway()
    test_fairness_plan()
    check(overload.med([None, 2, 4]) == 3 and overload.med([None]) is None, "median skips the missing")
    if failures:
        print("test_overload_tools: %d FAILED" % len(failures))
        return 1
    print("test_overload_tools: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
