#!/usr/bin/env python3
"""test_loss_tools.py: tools/bench/stalls.py and tools/bench/unfinished.py, on synthetic series and records worked out by hand. Counts only: no timing.

  * stalls.py: a series of known samples gives the stalled share, the longest stall and the lowest rate over the median, inside the window
    (the warm-up and the drain are left out); a series too short gives nothing; the transfer's goodput is read from the transfer's record
  * unfinished.py: a failed run's sender record is read (sent, confirmed, outstanding) and a run that ended is not listed
  * the plan gives the transfer's sender the same loss filter as the requests (and none at loss 0)
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import stalls  # noqa: E402

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what)


def test_window():
    # t_ms, requests sent, responses received. Window 2000 .. 3000 ms: the samples at 2000 (the first: its difference is taken from 1900,
    # outside) are the intervals ending at 2100 .. 3000.
    s = [(0, 0, 0), (1000, 10, 10), (1900, 20, 20), (2000, 30, 30), (2100, 40, 40), (2200, 50, 50), (2300, 60, 50), (2400, 70, 50), (2500, 80, 60),
         (2600, 90, 70), (2700, 100, 80), (2800, 110, 90), (2900, 120, 100), (3000, 130, 110), (3100, 140, 110), (3200, 150, 110)]
    n, share, longest, low = stalls.window_stats(s, 2000, 3000)
    # intervals ending 2100 .. 3000: 10 of them; responses 10, 10, 0, 0, 10, 10, 10, 10, 10, 10; two stalled (2300, 2400) of 100 ms
    check(n == 10, "samples in the window: %r" % n)
    check(abs(share - 20.0) < 1e-9, "stalled share 2 of 10 is 20 %%: %r" % share)
    check(longest == 200, "the longest stall is two samples of 100 ms: %r" % longest)
    check(low == 0.0, "the lowest sample is a stalled one: %r" % low)
    # an uneven interval counts by its own length: 5 responses in 50 ms are the same rate as 10 in 100 ms
    s = [(0, 0, 0), (2000, 0, 0), (2100, 0, 10), (2150, 0, 15), (2250, 0, 25), (2350, 0, 35)]
    n, share, longest, low = stalls.window_stats(s, 2000, 3000)
    check(n == 4 and share == 0 and longest == 0 and abs(low - 100.0) < 1e-9, "rates by the interval's own length: %r" % ((n, share, longest, low),))
    # a dip that is not a stall: 1 response in 100 ms against a median of 10
    s = [(2000, 0, 0), (2100, 0, 10), (2200, 0, 11), (2300, 0, 21), (2400, 0, 31)]
    n, share, longest, low = stalls.window_stats(s, 2000, 3000)
    check(n == 4 and share == 0 and abs(low - 10.0) < 1e-9, "a dip of a tenth of the median: %r" % ((n, share, longest, low),))
    check(stalls.window_stats([(2000, 0, 0), (2100, 0, 1)], 2000, 3000) == (None, None, None, None), "two samples are not enough")


def test_figures(tmp):
    d = os.path.join(tmp, "run")
    os.makedirs(d)
    with open(os.path.join(d, "series.csv"), "w") as f:
        f.write("run_peer,schema,t_ms,scope,peer,messages_sent,messages_received\n")
        for t, sent, got in ((0, 0, 0), (2000, 5, 5), (2100, 10, 10), (2200, 15, 10), (2300, 20, 20)):
            f.write("req,12,%d,instance,,%d,%d\nresp,12,%d,instance,,0,99\n" % (t, sent, got, t))
    rec = {"bench": {"warmup_s": 2.0, "duration_s": 10.0},
           "peers": [{"name": "req", "summary": {}},
                     {"name": "xfer", "summary": {"tx_messages": 4, "tx_confirmed": 4, "tx_payload_bytes": 4 * 64 * 1048576, "msgs_per_s": 3.0}}]}
    out = stalls.figures(d, rec)
    check(out["samples"] == 3 and abs(out["stalled"] - 100.0 / 3) < 1e-9 and out["longest"] == 100, "the series of the load source only: %r" % out)
    out_resp = stalls.figures(d, rec, "resp")
    check(out_resp["samples"] == 3 and out_resp["stalled"] == 100.0 and out_resp["longest"] == 300, "the responder's series (a constant count of receipts: every interval stalled): %r" % out_resp)
    check(out["xfer_msgs"] == 4 and abs(out["xfer_gbs"] - 3 * 64 * 1048576 / 1e9) < 1e-12, "the transfer's goodput is its rate times its message size: %r" % out)


def test_unfinished(tmp):
    base = os.path.join(tmp, "runs", "swp")
    for name, state, sent, conf in (("unoptimized.loss=50.0.r1.aaaa", "failed", 1000, 900), ("unoptimized.loss=50.0.r2.bbbb", "failed", 3000, 2900),
                                    ("unoptimized.loss=50.0.r3.cccc", "complete", 5, 5), ("unoptimized.loss=1.0.r1.dddd", "complete", 9, 9)):
        d = os.path.join(base, name)
        os.makedirs(d)
        json.dump({"state": state}, open(os.path.join(d, "status.json"), "w"))
        json.dump({"tx_messages": sent, "tx_confirmed": conf, "tx_timed_out": 0}, open(os.path.join(d, "req.json"), "w"))
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "unfinished.py"), os.path.join(tmp, "runs"), "swp"],
                       capture_output=True, text=True)
    check(r.returncode == 0, "unfinished.py exits 0: %s" % r.stderr)
    check("| loss=50.0 | 2 / 3 | 2000 | 1900 | 100 |" in r.stdout, "two of three runs failed, medians of sent, confirmed, outstanding: %s" % r.stdout)
    check("loss=1.0" not in r.stdout, "a point whose runs ended is not listed: %s" % r.stdout)


def test_plan(tmp):
    import plan
    import sweep as sw
    text = open(os.path.join(ROOT, "tools", "bench", "sweeps", "reqresp_mixed_loss.toml")).read()
    path = os.path.join(tmp, "mixed.toml")
    with open(path, "w") as f:
        f.write(text.replace('name = "reqresp_mixed_loss"', 'name = "mixed"').replace("values = [0.1, 1, 5]", "values = [0, 1]"))
    runs = plan.expand(sw.load(path))
    check(len(runs) == 10, "two points of five repeats planned: %d" % len(runs))
    for run in runs:
        x = [p for p in run["processes"] if p["name"] == "xfer"][0]["argv"]
        loss = run["vary"]["loss"]
        check(("--drop-rate" in x) == (loss > 0), "the transfer's sender has the loss filter exactly when there is loss (%s): %s" % (loss, " ".join(x)))


def main():
    test_window()
    with tempfile.TemporaryDirectory() as tmp:
        test_figures(tmp)
        test_unfinished(tmp)
        test_plan(tmp)
    if failures:
        print("test_loss_tools: %d FAILED" % len(failures))
        return 1
    print("test_loss_tools: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
