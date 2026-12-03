"""The spread two invocations of a sweep must agree within (the sweep's `[spread]`), and the comparison of two runs/<sweep> folders.

  range_over_median   (max - min) / median of the values
  iqr_over_median     (q3 - q1) / median, quartiles by linear interpolation

For each point and variant: the repeats of one invocation have a median; the two invocations agree at that point when the
statistic of the two medians is within the limit. The repeats' own spread is shown for each invocation too. The values are
the load sources' rate of each run (the mean of the `msgs_per_s` of the peers that send), taken from the run records of the
complete runs.
"""
import json
import os


def median(v):
    s = sorted(v)
    n = len(s)
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2


def quantile(v, q):
    s = sorted(v)
    if len(s) == 1:
        return s[0]
    pos = q * (len(s) - 1)
    lo = int(pos)
    hi = min(lo + 1, len(s) - 1)
    return s[lo] + (s[hi] - s[lo]) * (pos - lo)


def statistic(name, v):
    """The spread statistic of values, as a fraction (0.05 = 5 %); None for fewer than two values or a zero median."""
    if len(v) < 2 or median(v) == 0:
        return None
    if name == "range_over_median":
        return (max(v) - min(v)) / median(v)
    if name == "iqr_over_median":
        return (quantile(v, 0.75) - quantile(v, 0.25)) / median(v)
    raise ValueError("unknown spread statistic %r" % name)


def rate_of(record):
    rates = [p["summary"]["msgs_per_s"] for p in record["peers"]
             if p["summary"].get("role") in ("sender", "both") and p["name"] != "xfer" and p["summary"].get("msgs_per_s")]
    return sum(rates) / len(rates) if rates else None


def load(sweep_dir):
    """{(variant, value): [(rate, orientation_only, eligible)]} of the complete runs of a runs/<sweep> folder."""
    out = {}
    for name in sorted(os.listdir(sweep_dir)):
        d = os.path.join(sweep_dir, name)
        try:
            with open(os.path.join(d, "status.json")) as f:
                if json.load(f)["state"] != "complete":
                    continue
            with open(os.path.join(d, "run.json")) as f:
                rec = json.load(f)
        except (OSError, ValueError, KeyError):
            continue
        b = rec.get("bench")
        rate = rate_of(rec)
        if b is None or rate is None:
            continue
        out.setdefault((b["variant"], json.dumps(b["value"])), []).append((b["repeat"], rate, b["orientation_only"], b["eligible"]))
    return out


def compare(a_dir, b_dir, statistic_name, limit_percent):
    """(lines, ok): one line per point and variant found in both folders; ok when every point agrees within the limit."""
    a, b = load(a_dir), load(b_dir)
    keys = sorted(set(a) | set(b), key=lambda k: (k[0], float(k[1]) if k[1].replace(".", "", 1).isdigit() else 0, k[1]))
    lines = ["%-12s %-8s %24s %24s %11s %7s" % ("variant", "value", "invocation A: median (n, spread)", "invocation B: median (n, spread)",
                                               "A vs B", "limit")]
    ok = bool(keys)
    for k in keys:
        if k not in a or k not in b:
            lines.append("%-12s %-8s only in %s" % (k[0], k[1], "A" if k in a else "B"))
            ok = False
            continue
        va, vb = [x[1] for x in a[k]], [x[1] for x in b[k]]
        ma, mb = median(va), median(vb)
        between = statistic(statistic_name, [ma, mb])
        within = []
        for v in (va, vb):
            s = statistic(statistic_name, v)
            within.append("%.1f%%" % (100 * s) if s is not None else "-")
        agree = between is not None and 100 * between <= limit_percent
        ok = ok and agree
        lines.append("%-12s %-8s %14.1f (%d, %6s) %14.1f (%d, %6s) %10.2f%% %6g%%  %s" % (
            k[0], k[1], ma, len(va), within[0], mb, len(vb), within[1], 100 * (between or 0), limit_percent, "within" if agree else "EXCEEDS"))
    return lines, ok
