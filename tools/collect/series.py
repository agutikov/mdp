"""Stability figures from the CSV time series of a peer: rate variance and stalls.

One row per sampling interval and scope; the instance rows are used. `rows` are dicts of strings as csv.DictReader
yields them (or numbers).
"""
import math

import common

RATE_COUNTERS = ("tx_packets", "rx_packets", "messages_delivered")


def cv(values):
    """Coefficient of variation: population standard deviation over the mean; None when the mean is 0."""
    n = len(values)
    mean = sum(values) / n
    if mean <= 0:
        return None
    return math.sqrt(sum((v - mean) ** 2 for v in values) / n) / mean


def stability(rows):
    """The `stability` section: CV of the interval rate of three counters, and the stalls.

    A stall is an interval in which neither rx_packets nor tx_packets advanced while `pending_transmissions` was above
    0 at both of its ends. `stall_intervals` counts them, `longest_stall_ms` is the longest run of consecutive ones.
    """
    rows = [r for r in rows if r.get("scope") == "instance"]
    if len(rows) < 3:
        return common.unavailable("fewer than 3 samples in the time series")
    t = [float(r["t_ms"]) for r in rows]
    if any(b <= a for a, b in zip(t, t[1:])):
        return common.unavailable("t_ms does not increase: no variance is claimed")
    dts = [(b - a) / 1000.0 for a, b in zip(t, t[1:])]
    out = common.ok(intervals=len(dts))
    for k in RATE_COUNTERS:
        v = [int(r[k]) for r in rows]
        if any(b < a for a, b in zip(v, v[1:])):
            out[k + "_cv"] = common.unavailable("%s decreases between samples" % k)
            continue
        c = cv([(b - a) / dt for (a, b), dt in zip(zip(v, v[1:]), dts)])
        out[k + "_cv"] = c if c is not None else common.unavailable("%s did not advance" % k)
    tx = [int(r["tx_packets"]) for r in rows]
    rx = [int(r["rx_packets"]) for r in rows]
    pend = [int(r["pending_transmissions"]) for r in rows]
    stalled = [rx[i + 1] == rx[i] and tx[i + 1] == tx[i] and pend[i] > 0 and pend[i + 1] > 0 for i in range(len(dts))]
    longest = run = 0.0
    for s, dt in zip(stalled, dts):
        run = run + dt * 1000 if s else 0.0
        longest = max(longest, run)
    out["stall_intervals"] = sum(stalled)
    out["longest_stall_ms"] = longest
    return out
