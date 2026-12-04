#!/usr/bin/env python3
"""test_recovery_tools.py: tools/bench/recovery.py on series and records worked out by hand. Counts only: no timing.

  * the retransmission timer: with a timeout of 200 ms and a wait that doubles the k-th resend is at 200 (2^k - 1) ms: 200, 600, 1400, 3000, 6200
  * the burst of B datagrams with W requests open hits ceil(B / W) rounds: B = 1 .. 64 of W = 64 is one round (recovery 200 ms), 65 .. 128 two (400 ms), 256 four (1600 ms
    from the last drop, 3000 ms from the first); only a burst that takes all W requests stalls the loop
  * an outage of T from the first datagram ends at the first resend at or after T: 0.5 s at 600 ms, 2 s at 3000 ms, 5 s at 6200 ms, a path with no outage at 0
  * a request held for T completes with the first resend at or after T; the others flow until the sender's room (max_enqueued_packets ids after the held one) is used up, then the loop is quiet until it completes
  * the restart: the time after the responder was started again at which the loop is back at a tenth of its baseline, or "not within the run"; the kill and start times from the driver's note
  * the shape of a series: the baseline is the median rate after the warm-up, the lowest sample over it, the time below half of it, the longest quiet stretch and
    the series time at which it ends
  * a series without a stall has none; runs under two profiles make two points
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import recovery  # noqa: E402

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what)


def test_timer():
    check([recovery.at_retransmission(200.0, k) for k in range(1, 6)] == [200.0, 600.0, 1400.0, 3000.0, 6200.0], "200 (2^k - 1): 200, 600, 1400, 3000, 6200")
    check(recovery.at_retransmission(100.0, 3) == 700.0, "the timeout scales it: 100 (2^3 - 1) = 700")


def test_expected_burst():
    check(recovery.expected_burst(200.0, 1, 64) == (200.0, 0.0), "one datagram: one round, recovery 200, no stall: %r" % (recovery.expected_burst(200.0, 1, 64),))
    check(recovery.expected_burst(200.0, 16, 64) == (200.0, 0.0), "16 of 64 open: a round, no stall")
    check(recovery.expected_burst(200.0, 64, 64) == (200.0, 200.0), "64 of 64 open: one round and the loop is quiet for 200")
    check(recovery.expected_burst(200.0, 65, 64) == (400.0, 600.0), "65 of 64: two rounds, 400 from the last drop and 600 from the first")
    check(recovery.expected_burst(200.0, 256, 64) == (1600.0, 3000.0), "256 of 64: four rounds, 1600 from the last drop and 3000 from the first: %r" % (recovery.expected_burst(200.0, 256, 64),))


def test_expected_outage():
    t = [recovery.expected_outage(200.0, ms) for ms in (0, 500, 2000, 5000)]
    check(t == [0.0, 600.0, 3000.0, 6200.0], "the first resend at or after the outage: %r" % (t,))
    check(recovery.expected_outage(200.0, 600) == 600.0, "an outage that ends exactly at a resend: that resend (the filter drops what is sent before it ends)")


def test_expected_hold():
    # others at 10 000/s, 65 536 ids of room: the room is used up after 6 553.6 ms
    check(recovery.expected_hold(200.0, 0, 10000.0, 65536) == (0.0, 0.0), "no hold: nothing")
    check(recovery.expected_hold(200.0, 1000, 10000.0, 65536) == (1400.0, 0.0), "1 s: the resend at 1400 ms completes it, the room lasts 6.5 s: the others never stop")
    check(recovery.expected_hold(200.0, 5000, 10000.0, 65536) == (6200.0, 0.0), "5 s: the resend at 6200 ms comes before the room is used up (6553.6 ms)")
    done, quiet = recovery.expected_hold(200.0, 10000, 10000.0, 65536)
    check(done == 12600.0 and abs(quiet - (12600.0 - 6553.6)) < 1e-9, "10 s: completes at 12600 ms, the loop is quiet from 6553.6 ms: %r" % ((done, quiet),))


def test_resumed():
    # 1000/s for 2000 ms; the responder is started again at 2000 ms; 15 samples (1500 ms) without a response, then 5 at the old rate: the first
    # sample at or above a tenth of the baseline is the one at 3600 ms, 1600 ms after the start
    s = series([100] * 20 + [0] * 15 + [100] * 5)
    r, observed = recovery.resumed(s, 2000, 4000, 1000.0)
    check(r == 1600 and observed == 2000, "back at the first sample at or above a tenth of the baseline after the start: %r" % ((r, observed),))
    # a burst of 5 responses in one sample (50/s) is below a tenth: not a loop that moves
    r, observed = recovery.resumed(series([100] * 20 + [0] * 5 + [5] + [0] * 14), 2000, 4000, 1000.0)
    check(r is None, "50 responses a second against a baseline of 1000 is not back: %r" % (r,))
    r, observed = recovery.resumed(series([100] * 20 + [0] * 20), 2000, 4000, 1000.0)
    check(r is None and observed == 2000, "no sample after the start: not within the run, 2000 ms observed: %r" % ((r, observed),))
    check(recovery.restart_times({"drivers": ["resp killed at 11.36 s, down 0.5 s; started again at 12.14 s on the same port", "resp stopped by SIGTERM"]}) == (11.36, 12.14),
          "the kill and the start are read from the driver's note")
    check(recovery.restart_times({"drivers": []}) == (None, None), "no driver, no restart")


def series(rates, interval=100, start=0):
    """[(t_ms, cumulative responses)] from a list of responses per sample."""
    out = [(start, 0)]
    n = 0
    t = start
    for r in rates:
        t += interval
        n += r
        out.append((t, n))
    return out


def test_shape():
    # 10 samples of 100 responses (1000/s), then two without (a stall of 200 ms), then 10 more: warm-up 500 ms, end 2.2 s
    s = series([100] * 10 + [0, 0] + [100] * 10)
    f = recovery.shape(s, 500, 2200)
    check(f["baseline"] == 1000.0, "the baseline is the median rate after the warm-up, per second: %r" % f["baseline"])
    check(f["lowest"] == 0.0, "the lowest sample is 0 % of it")
    check(f["below_half"] == 200, "two samples of 100 ms under half: %r" % f["below_half"])
    check(f["stall"] == 200 and f["stall_end"] == 1300, "a quiet stretch of 200 ms that ends at the first response, 1300 ms into the series: %r" % ((f["stall"], f["stall_end"]),))
    g = recovery.shape(series([100] * 20), 500, 2000)
    check(g["stall"] == 0 and g["stall_end"] is None and g["below_half"] == 0 and g["lowest"] == 100.0, "no stall in a flat series: %r" % g)
    # the longest of two stretches
    h = recovery.shape(series([100] * 6 + [0] + [100] * 4 + [0, 0, 0] + [100] * 6), 500, 2100)
    check(h["stall"] == 300 and h["stall_end"] == 1500, "the longer of two quiet stretches counts: %r" % ((h["stall"], h["stall_end"]),))
    # an outage from the start: the warm-up is quiet, the baseline is taken after it
    k = recovery.shape(series([0] * 12 + [100] * 12), 500, 2400)
    check(k["stall"] == 1200 and k["stall_end"] == 1300 and k["baseline"] == 1000.0, "a stall from the start: %r" % k)


def test_oneway_and_rates():
    check(recovery.is_oneway({"requests_sent": 0, "tx_messages": 10}) and not recovery.is_oneway({"requests_sent": 5, "tx_messages": 5}), "a run without requests is one-way")
    s = series([100] * 10 + [50] * 10)
    check(recovery.rate_between(s, 0, 1000) == 1000.0 and recovery.rate_between(s, 1000, 2000) == 500.0, "the rate between two times of the series, per second")
    check(recovery.rate_between(s, 1500, 5000) is None, "None past the end of the series")


def test_timeout_and_states():
    rec = {"peers": [{"name": "req", "summary": {"library_config": "a=b;packet_retransmission_timeout=250ms;c=d"}}]}
    check(recovery.timeout_ms(rec) == 250.0, "the timeout is read from the library configuration of the run")
    check(recovery.timeout_ms({"peers": [{"name": "req", "summary": {}}]}) == 200.0, "200 ms when it cannot be read")
    check(recovery.spanned([1.0, 2.0, 3.0]) == "2 [1-3]" and recovery.spanned([5.0, 5.0]) == "5" and recovery.spanned([None]) == "-", "median and range of a column")


def main():
    test_timer()
    test_expected_burst()
    test_expected_outage()
    test_expected_hold()
    test_shape()
    test_resumed()
    test_oneway_and_rates()
    test_timeout_and_states()
    if failures:
        print("test_recovery_tools: %d FAILED" % len(failures))
        return 1
    print("test_recovery_tools: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
