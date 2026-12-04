#!/usr/bin/env python3
"""recovery.py RUNS_DIR SWEEP... [--variants A,B]: per point of a recovery sweep, what the loop did in time and what the retransmission timer predicts, as Markdown.

Sweeps and what is read (the requester's own series, `series.csv`, one sample of the library's counters about every 100 ms from the start of the
process; the responses received between two samples are its rate; the baseline of a run is the median rate of its samples after the warm-up):

  burst_drop   `reqresp_recovery_burst`: N consecutive data datagrams of the requester are dropped once (the library's filter, `--script drop@FIRSTxN`)
  outage       `reqresp_outage`: everything the requester sends is dropped for T from its first data datagram (`--outage T`)
  peer_restart `reqresp_peer_restart`, `peer_restart_oneway`: the runner kills the responder and starts it again on its port after T (driver `restart`, SIGKILL)
  hold         `reqresp_hold_message`: `tools/udp_shim.py` drops every transmission of one request for T (the first that begins a second after the warm-up)

Every figure is the median over the points' read runs (a run is read when it is complete and its only flags are the power state and a collector
that could not take its stability figure; a run whose verdicts failed is read too, and the failed verdicts are listed per point), and the
range in brackets. Per point (a variant at a value in **one power state**: the profile and governor of the runs' fingerprints are part of the
point, runs under two states are two rows):

  baseline /s       the median rate of the samples after the warm-up
  lowest %          the lowest sample's rate over the baseline
  below half ms     the time the samples under half the baseline add up to (whole series up to the end of generation: the burst of a run falls
                    after the warm-up, an outage and a restart may fall inside it)
  stall ms          the longest run of consecutive samples without a response, and `stall ends` the series time (ms from the start of the process) of the
                    first sample with a response after it
  recovery ms       `request_recovery_ms` of the requester's summary: the time from the last datagram the filter dropped to the completion of the
                    latest request that needed a retransmission (the library's filter, burst and outage only)
  expected          from the retransmission timer: with the timeout $t$ (`packet_retransmission_timeout`) and a wait that doubles, the k-th
                    retransmission of a message is at $t(2^k - 1)$ after its first transmission. A burst of $B$ datagrams with $W$ requests open hits
                    $r = \\lceil B / W \\rceil$ rounds (the originals, then the resends of the same $W$ requests): the last dropped datagram is the resend
                    at $t(2^{r-1} - 1)$ and the request completes with the next one at $t(2^r - 1)$, so the library's recovery time (last drop to completion)
                    is $t \\, 2^{r-1}$ and, when the burst takes all $W$ open requests, the loop is quiet for $t(2^r - 1)$ from the first drop;
                    an outage of $T$ from the first datagram ends the stall at the first $t(2^k - 1) \\geq T$; a request held for $T$ completes with the first
                    resend at or after $T$, and the loop, which flows at its baseline until `max_enqueued_packets` messages have been started after the held one
                    (the sender starts none further from the oldest unconfirmed), is quiet from then until that completion.
  requests          sent / responses received / timed out of the requester over the run; `unknown` is sent minus received minus timed out (requests the
                    run does not know the outcome of: still open at the end or ended by the restart)

    python3 tools/bench/recovery.py runs reqresp_recovery_burst reqresp_outage
    python3 tools/bench/recovery.py runs reqresp_peer_restart
"""
import argparse
import csv
import math
import re
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extras  # noqa: E402
import scaling  # noqa: E402
from lib import aggregate as ag  # noqa: E402

TOLERATED = scaling.TOLERATED
SAMPLE_MS = 100  # the series' own interval, about


def read(run):
    """Complete, and no flag but the power state, a collector without its stability figure and failed verdicts (a restart run fails some by construction)."""
    if run["state"] != "complete" or run["metrics"] is None or run["bench"] is None:
        return False
    return not any(f["flag"] not in TOLERATED + ("verdict_failed",) for f in run["bench"]["flags"])


def config_of(record, key):
    """The value of a library configuration key of the requester's run, as written, or None."""
    for p in record["peers"]:
        cfg = p["summary"].get("library_config") or ""
        for item in cfg.split(";"):
            k, _, v = item.partition("=")
            if k == key:
                return v
    return None


def timeout_ms(record):
    """`packet_retransmission_timeout` of the requester's library configuration, ms (200 when it cannot be read)."""
    v = config_of(record, "packet_retransmission_timeout")
    if v is not None:
        if v.endswith("ms"):
            return float(v[:-2])
        if v.endswith("s"):
            return float(v[:-1]) * 1000
    return 200.0


def at_retransmission(timeout, k):
    """Time of the k-th retransmission of a message after its first transmission, ms (the wait doubles)."""
    return timeout * (2 ** k - 1)


def expected_burst(timeout, burst, open_requests):
    """(expected recovery ms, expected stall ms or 0): the rounds of retransmissions a burst of `burst` datagrams hits with `open_requests` open."""
    r = max(1, math.ceil(burst / float(open_requests)))
    stall = at_retransmission(timeout, r) if burst >= open_requests else 0.0
    return timeout * 2 ** (r - 1), stall


def expected_outage(timeout, outage_ms):
    """The time from the first datagram at which the first resend that gets through is made, ms."""
    if outage_ms <= 0:
        return 0.0
    k = 1
    while at_retransmission(timeout, k) < outage_ms:
        k += 1
    return at_retransmission(timeout, k)


def expected_hold(timeout, hold_ms, rate, span):
    """(the time from the held request's first transmission to its completion, ms; how long the loop is quiet, ms) when one request is held for `hold_ms`
    while the others flow at `rate` per second and the sender starts no message more than `span` ids after the oldest unconfirmed one: the held request
    completes with the first resend at or after the hold; the others flow until `span` messages have been started after it, then nothing until it completes."""
    if hold_ms <= 0:
        return 0.0, 0.0
    done = expected_outage(timeout, hold_ms)
    full = 1000.0 * span / rate if rate > 0 else float("inf")
    return done, max(0.0, done - full)


def is_oneway(summary):
    """A one-way run has no requests: its loop moves with the confirmations the sender receives."""
    return not summary.get("requests_sent") and summary.get("tx_messages", 0) > 0


def load_series(run_dir, peer="req", column="messages_received"):
    """[(t_ms, count so far)] of the instance rows of process `peer`: the responses received (request/response) or the confirmations received (one-way)."""
    out = []
    with open(os.path.join(run_dir, "series.csv"), newline="") as f:
        for r in csv.DictReader(f):
            if r["run_peer"] == peer and r["scope"] == "instance":
                out.append((int(r["t_ms"]), int(r[column])))
    return out


def rate_between(series, from_ms, to_ms):
    """Responses per second between two times of the series (the samples at or after each time), or None."""
    a = next((x for x in series if x[0] >= from_ms), None)
    b = next((x for x in series if x[0] >= to_ms), None)
    if a is None or b is None or b[0] <= a[0]:
        return None
    return 1000.0 * (b[1] - a[1]) / (b[0] - a[0])


def shape(series, warm_ms, end_ms):
    """The loop's shape in time: dict of baseline rate, lowest sample over it, time below half, the longest stall and where it ends (None when absent)."""
    d = [(series[i][0], series[i][0] - series[i - 1][0], series[i][1] - series[i - 1][1]) for i in range(1, len(series)) if series[i][0] <= end_ms]
    base = [1000.0 * n / dt for t, dt, n in d if dt > 0 and t >= warm_ms]
    out = {"baseline": None, "lowest": None, "below_half": None, "stall": None, "stall_end": None}
    if len(base) < 3:
        return out
    b = statistics.median(base)
    out["baseline"] = b
    if b <= 0:
        return out
    out["lowest"] = 100.0 * 1000.0 * min(n / dt for _t, dt, n in d if dt > 0) / b
    out["below_half"] = sum(dt for _t, dt, n in d if dt > 0 and 1000.0 * n / dt < 0.5 * b)
    best = cur = 0
    end = None
    for t, dt, n in d:
        if n <= 0:
            cur += dt
            if cur > best:
                best, end = cur, None
        else:
            if cur == best and cur > 0 and end is None:
                end = t
            cur = 0
    out["stall"] = best
    out["stall_end"] = end if best > 0 else None
    return out


def figures(run_dir, record, bench):
    req = next(p["summary"] for p in record["peers"] if p["name"] == "req")
    oneway = is_oneway(req)
    column = "messages_confirmed_received" if oneway else "messages_received"
    ser = load_series(run_dir, "req", column)
    out = shape(ser, int(bench["warmup_s"] * 1000), int(bench["duration_s"] * 1000))
    out["series"] = ser
    out["oneway"] = oneway
    out["rate"] = req["msgs_per_s"]
    out["recovery"] = req.get("request_recovery_ms") if req.get("request_recovery_known") else None
    out["retx_share"] = req.get("retransmitted_bytes_share")
    out["rtt_max"] = req.get("rtt_us_max")
    out["sent"] = req.get("tx_messages") if oneway else req.get("requests_sent")
    out["received"] = req.get("tx_confirmed") if oneway else req.get("responses_received")
    out["timed_out"] = req.get("requests_timed_out", 0)
    out["peer_restarted"] = req.get("tx_peer_restarted", 0)
    out["unknown"] = (out["sent"] or 0) - (out["received"] or 0) - (req.get("requests_timed_out") or 0)
    # the others while one request is held: the rate from half a second into the hold to the earlier of its end and 6 s, over the rate before it (the hold
    # begins a second after the warm-up)
    hold_ms = seconds_of(bench.get("parameter"), bench.get("value"))
    out["during"] = None
    if bench.get("parameter") == "hold" and hold_ms:
        start = int((bench["warmup_s"] + 1.0) * 1000)
        before = rate_between(ser, int(bench["warmup_s"] * 1000), start)
        during = rate_between(ser, start + 500, start + int(min(hold_ms, 6000.0)))
        out["during"] = 100.0 * during / before if before and during is not None else None
    out["timeout"] = timeout_ms(record)
    out["span"] = int(config_of(record, "max_enqueued_packets") or 65536)
    counters = [(p["summary"].get("stats") or {}).get("counters") or {} for p in record["peers"]]
    total = lambda *names: sum(c.get(n, 0) for c in counters for n in names)
    out["duplicated"] = total("filter_duplicated")
    out["delayed"] = total("filter_delayed")
    out["absorbed"] = total("duplicates_dropped", "stale_dropped")
    out["app_dup"] = sum(p["summary"].get("rx_duplicates", 0) for p in record["peers"])
    out["mismatch"] = sum(p["summary"].get("rx_mismatches", 0) for p in record["peers"])
    out["retx"] = total("retransmissions_data")
    out["rtt"] = tuple(req.get(k) for k in ("rtt_us_p50", "rtt_us_p99", "rtt_us_p999", "rtt_us_max"))
    out["open"] = req.get("outstanding") or 1
    return out


def med(v):
    v = [x for x in v if x is not None]
    return statistics.median(v) if v else None


def fmt(x, digits=4):
    return "-" if x is None else ("%." + str(digits) + "g") % x


def spanned(v, digits=4):
    """median [smallest-largest] of a column."""
    v = [x for x in v if x is not None]
    if not v:
        return "-"
    if min(v) == max(v):
        return fmt(v[0], digits)
    return "%s [%s-%s]" % (fmt(statistics.median(v), digits), fmt(min(v), digits), fmt(max(v), digits))


DRIVER = re.compile(r"killed at ([0-9.]+) s, down ([0-9.]+) s; started again at ([0-9.]+) s")


def restart_times(bench):
    """(killed at, started again at) in seconds from the start of the run, from the driver's own note, or (None, None)."""
    for d in bench.get("drivers") or []:
        m = DRIVER.search(d if isinstance(d, str) else str(d))
        if m:
            return float(m.group(1)), float(m.group(3))
    return None, None


def resumed(series, up_ms, end_ms, baseline):
    """(ms after the responder was started again at which the loop was back at a tenth of its baseline rate, or None; the ms observed after it)."""
    for i in range(1, len(series)):
        t, dt = series[i][0], series[i][0] - series[i - 1][0]
        if t > up_ms and t <= end_ms and dt > 0 and baseline and 1000.0 * (series[i][1] - series[i - 1][1]) / dt >= 0.1 * baseline:
            return t - up_ms, end_ms - up_ms
    return None, end_ms - up_ms


def points(runs_dir, sweep, variants):
    base = os.path.join(runs_dir, sweep)
    pts = {}
    for run in ag.read_sweep(runs_dir, sweep, True):
        b = run["bench"]
        if not b or not read(run) or (variants and b["variant"] not in variants):
            continue
        d = os.path.join(base, run["folder"])
        rec = extras.load(d)
        key = (scaling.state_of(rec), b["variant"], ag.value_key(b["value"]))
        p = pts.setdefault(key, {"variant": b["variant"], "value": b["value"], "param": b["parameter"], "state": key[0], "figs": [], "failed": set(), "drivers": b.get("drivers") or []})
        f = figures(d, rec, b)
        killed, up = restart_times(b)
        if killed is not None:
            ser = f["series"]
            f["killed_s"], f["up_s"] = killed, up
            f["resume_ms"], f["observed_ms"] = resumed(ser, up * 1000, int(b["duration_s"] * 1000), f["baseline"])
            f["last_before_ms"] = max((t for (t, n), (t0, n0) in zip(ser[1:], ser) if t <= killed * 1000 and n > n0), default=None)
            f["exit"] = {p["name"]: p["summary"].get("exit_status") for p in rec["peers"]}
            f["restarted"] = {p["name"]: (p["summary"].get("stats") or {}).get("counters", {}).get("peers_restarted", 0) for p in rec["peers"]}
            f["stale_incarnation"] = sum(((p["summary"].get("stats") or {}).get("counters") or {}).get("stale_incarnation", 0) for p in rec["peers"])
            f["ineligible"] = not b.get("eligible")
        f["failed_verdicts"] = failed_verdicts(rec)
        p["figs"].append(f)
        p["failed"].update(f["failed_verdicts"])
    return pts


def failed_verdicts(record):
    """["process/verdict"] of the verdicts that failed, per process (the verdicts of a run are those of its processes)."""
    out = []
    for p in record["peers"]:
        for name, vv in ((p.get("verdicts") or {}).get("verdicts") or {}).items():
            if vv.get("status") == "fail":
                out.append("%s/%s" % (p["name"], name))
    return sorted(out)


def seconds_of(param, value):
    if param in ("peer_restart", "outage", "hold"):
        return float(value) * 1000 if not isinstance(value, str) else (float(value[:-2]) if value.endswith("ms") else float(value[:-1]) * 1000)
    return None


def table(runs_dir, sweep, variants):
    pts = points(runs_dir, sweep, variants)
    if not pts:
        return ["(no read run of %s under %s)" % (sweep, runs_dir), ""]
    first = next(iter(pts.values()))
    param = first["param"]
    out = ["### `%s` (varied `%s`)\n" % (sweep, param)]
    if param in ("duplication", "reorder"):
        return out + impairment_table(pts, param)
    if param == "peer_restart":
        return out + restart_table(pts, param)
    hold = param == "hold"
    head = [param, "variant", "state", "runs", "baseline /s", "lowest %", "below half ms", "stall ms", "stall ends (ms)", "recovery ms", "round trip max ms"] + (["others during the hold, % of before"] if hold else []) + ["expected", "requests sent / received / timed out / unknown", "failed verdicts"]
    out += ["| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[2], k[0])):
        p = pts[key]
        f = p["figs"]
        t = med([x["timeout"] for x in f])
        w = med([x["open"] for x in f])
        value = p["value"]
        exp = "-"
        if param == "burst_drop":
            rec, stall = expected_burst(t, value, w)
            exp = "recovery %s, stall %s" % (fmt(rec, 4), fmt(stall, 4))
        elif param == "outage":
            ms = seconds_of(param, value)
            exp = "no outage" if not ms else "first resend through at %s" % fmt(expected_outage(t, ms), 4)
        elif param == "hold":
            ms = seconds_of(param, value)
            done, quiet = expected_hold(t, ms, med([x["baseline"] for x in f]), med([x["span"] for x in f]))
            exp = "no hold" if not ms else "held request completes at %s, loop quiet %s" % (fmt(done, 4), fmt(quiet, 4))
        elif param == "peer_restart":
            exp = "see the page"
        cells = [ag.value_text(param, value), p["variant"], p["state"], str(len(f)),
                 spanned([x["baseline"] for x in f], 4), spanned([x["lowest"] for x in f], 3), spanned([x["below_half"] for x in f], 4),
                 spanned([x["stall"] for x in f], 4), spanned([x["stall_end"] for x in f], 4), spanned([x["recovery"] for x in f], 4),
                 spanned([None if x["rtt"][3] is None else x["rtt"][3] / 1000.0 for x in f], 5)] + ([spanned([x["during"] for x in f], 3)] if hold else []) + [exp,
                 "%s / %s / %s / %s" % tuple(fmt(med([x[k] for x in f]), 6) for k in ("sent", "received", "timed_out", "unknown")),
                 ", ".join(sorted(p["failed"])) or "none"]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def impairment_table(pts, param):
    """Duplication and reordering: the rate against the clean point, what the filter did and what the receiver made of it."""
    head = [param, "variant", "state", "runs", "requests/s (spread)", "against the first value", "datagrams duplicated / delayed by the filter (both peers, run)", "dropped as duplicate or stale (both peers)",
            "duplicates or mismatches seen by the application", "data retransmissions", "round trip p50 / p99 / p99.9 / max ms", "failed verdicts"]
    out = ["| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    ref = {}
    for key in sorted(pts, key=lambda k: (k[1], k[2], k[0])):
        p = pts[key]
        f = p["figs"]
        rates = [x["rate"] for x in f]
        m = statistics.median(rates)
        ref.setdefault((p["state"], p["variant"]), m)
        spread = (max(rates) - min(rates)) / m if m else 0.0
        cells = [ag.value_text(param, p["value"]), p["variant"], p["state"], str(len(f)), "%s (%s%%)" % (fmt(m, 4), fmt(100 * spread, 2)), "%.3f" % (m / ref[(p["state"], p["variant"])]),
                 "%s / %s" % (fmt(med([x["duplicated"] for x in f]), 5), fmt(med([x["delayed"] for x in f]), 5)), fmt(med([x["absorbed"] for x in f]), 5),
                 "%s / %s" % (fmt(med([x["app_dup"] for x in f]), 3), fmt(med([x["mismatch"] for x in f]), 3)), fmt(med([x["retx"] for x in f]), 5),
                 " / ".join(fmt(None if med([x["rtt"][i] for x in f]) is None else med([x["rtt"][i] for x in f]) / 1000.0, 4) for i in range(4)),
                 ", ".join(sorted(p["failed"])) or "none"]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def restart_table(pts, param):
    """The responder is killed and started again on its port: what the requester's loop did, per point over the repeats (a restart run fails some verdicts by
    construction and is read with them listed)."""
    head = [param, "variant", "state", "runs", "responder killed / started again (s, median)", "back at a tenth of the baseline after (ms, median [range])", "runs not back within the run",
            "observed after the start (ms, median)", "requests sent / answered / ended by the restart (median)", "peers restarted (requester / responder)", "stale incarnation datagrams (median)",
            "exit status (requester / responder)", "failed verdicts (runs)"]
    out = ["| " + " | ".join(head) + " |", "|" + " --- |" * len(head)]
    for key in sorted(pts, key=lambda k: (k[1], k[2], k[0])):
        p = pts[key]
        f = p["figs"]
        failed = {}
        for x in f:
            for v in x["failed_verdicts"]:
                failed[v] = failed.get(v, 0) + 1
        exits = sorted({"%s / %s" % (x["exit"].get("req"), x["exit"].get("resp")) for x in f})
        restarted = sorted({"%s / %s" % (x["restarted"].get("req"), x["restarted"].get("resp")) for x in f})
        cells = [ag.value_text(param, p["value"]), p["variant"], p["state"], str(len(f)),
                 "%s / %s" % (fmt(med([x["killed_s"] for x in f]), 5), fmt(med([x["up_s"] for x in f]), 5)),
                 spanned([x["resume_ms"] for x in f], 4) if any(x["resume_ms"] is not None for x in f) else "not within the run",
                 str(sum(1 for x in f if x["resume_ms"] is None)), fmt(med([x["observed_ms"] for x in f]), 5),
                 "%s / %s / %s" % tuple(fmt(med([x[k] for x in f]), 7) for k in ("sent", "received", "peer_restarted")), ", ".join(restarted),
                 fmt(med([x["stale_incarnation"] for x in f]), 3), ", ".join(exits), ", ".join("%s (%d)" % kv for kv in sorted(failed.items())) or "none"]
        out.append("| " + " | ".join(cells) + " |")
    out.append("")
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("runs_dir")
    ap.add_argument("sweeps", nargs="+")
    ap.add_argument("--variants")
    a = ap.parse_args(argv)
    variants = set(a.variants.split(",")) if a.variants else None
    for s in a.sweeps:
        if not os.path.isdir(os.path.join(a.runs_dir, s)):
            print("recovery.py: no sweep %s under %s" % (s, a.runs_dir), file=sys.stderr)
            return 2
        print("\n".join(table(a.runs_dir, s, variants)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
