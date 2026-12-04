"""The bottleneck ranking of the report (`suite_report.py ranking PROFILES_DIR`): the ranking rule of the bottleneck list as code.

Input: the profile jobs of a data directory (`profiles/<job>/profile.json`, and the short takes `<job>.r2`, `<job>.r3`, which `profile.py run`
writes) and the `[[probe_pair]]` entries of the manifest: a base job and its probe (a what-if by a configuration key or a peer flag), the
metric both are read by, and the bottleneck id the pair belongs to.

The rule (written in the output as well): per pair, the median over the takes of the base and of the probe in the metric of the pair; the
ratio is probe over base; the factor is the larger of the ratio and its inverse. Rates rank before sizes (a size is not a rate: the table says
`x times less`); inside the rates, the pairs whose base job is a point of a request/response sweep (the primary workload, Q-013) come first, then
the factor, largest first; a bottleneck takes the best of its pairs. A job that is in no pair is listed with the profile's own evidence (the
busiest thread and its leading self frames) and has no rank. A job the data's selection rule added (`auto-...`) is marked auto.

The metrics (each is a field of `profile.json`, taken as `profile.py rates` reads it):
  data datagrams per second of the counter window   `window_rates.stat`
  messages per second of the counter window         `msgs_per_s` of the receiving process's summary (the messages it completed)
  resident size of the requester                    the largest resident size the series saw of the process `req`
"""
import json
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
from lib import suite_manifest as sm  # noqa: E402

def _datagram_rate(p):
    return (p.get("window_rates") or {}).get("stat")


def _receiver_messages(p):
    return next((s.get("msgs_per_s") for s in (p.get("summaries") or {}).values() if s.get("role") == "receiver"), None)


def _requester_resident_mib(p):
    sizes = [k for _t, role, k in (p.get("rss_kib") or []) if role == "req"]
    return max(sizes) / 1024.0 if sizes else None


METRICS = {
    "data datagrams per second of the counter window": ("rate", _datagram_rate),
    "messages per second of the counter window": ("rate", _receiver_messages),
    "resident size of the requester": ("size", _requester_resident_mib),
}


def job_folders(profiles, job):
    """[folder] of the takes of a job in a profiles directory: `<job>`, `<job>.r2`, `<job>.r3` (the ones that exist, in that order)."""
    out = []
    for suffix in ("", ".r2", ".r3"):
        d = os.path.join(profiles, job + suffix)
        if os.path.isfile(os.path.join(d, "profile.json")):
            out.append(d)
    return out


def load(folder):
    with open(os.path.join(folder, "profile.json")) as f:
        return json.load(f)


def metric_of(profiles, job, metric):
    """(median over the takes, [value of each take]) or None when no take of the job has the metric."""
    fn = METRICS[metric][1]
    vals = []
    for d in job_folders(profiles, job):
        try:
            v = fn(load(d))
        except (OSError, ValueError, KeyError, TypeError):
            v = None
        if v is not None:
            vals.append(v)
    return (statistics.median(vals), vals) if vals else None


def all_jobs(profiles):
    """The jobs present: names without the take suffix, sorted."""
    names = set()
    if not os.path.isdir(profiles):
        return []
    for n in os.listdir(profiles):
        if not os.path.isfile(os.path.join(profiles, n, "profile.json")):
            continue
        base = n
        for s in (".r2", ".r3"):
            if n.endswith(s):
                base = n[:-len(s)]
        names.add(base)
    return sorted(names)


def primary_pair(m, base):
    """True when the base job is a point of a request/response sweep (the primary workload)."""
    cfg = sm.profile_configs().get(base)
    if cfg is None:
        return False
    s = sm.sweep_of(cfg["sweep"])
    if isinstance(s, Exception):
        return False
    return s.klass == "reqresp"


def fmt(x):
    if x is None:
        return "-"
    if abs(x) >= 1000:
        return "%.0f" % x
    return "%.4g" % x


def pair_rows(m, profiles):
    rows = []
    for pr in m.pairs:
        metric = pr["metric"]
        kind = METRICS[metric][0]
        b = metric_of(profiles, pr["base"], metric)
        p = metric_of(profiles, pr["probe"], metric)
        row = {"bottleneck": pr["bottleneck"], "base": pr["base"], "probe": pr["probe"], "metric": metric, "kind": kind, "base_value": None, "probe_value": None,
               "ratio": None, "factor": None, "takes": None, "primary": primary_pair(m, pr["base"])}
        if b and p and b[0]:
            row.update(base_value=b[0], probe_value=p[0], ratio=p[0] / b[0], takes=(len(b[1]), len(p[1])))
            r = row["ratio"]
            row["factor"] = (1.0 / r if r < 1 else r) if r > 0 else None
        rows.append(row)
    return rows


def bottleneck_order(rows):
    """[(bottleneck id, [its rows])] in rank order: primary-workload rates, other rates by the factor, then sizes; a bottleneck with no measured pair last."""
    by = {}
    for r in rows:
        by.setdefault(r["bottleneck"], []).append(r)

    def key(item):
        ident, rs = item
        measured = [r for r in rs if r["factor"] is not None]
        if not measured:
            return (3, 0, ident)
        rates = [r for r in measured if r["kind"] == "rate"]
        if not rates:
            return (2, 0, ident)
        best = max(r["factor"] for r in rates)
        prim = any(r["primary"] for r in rates)
        return (0 if prim else 1, -best, ident)
    return sorted(by.items(), key=key)


def ratio_text(r):
    if r["ratio"] is None:
        return "not measured"
    if r["kind"] == "size":
        return "%.3g of the base (%.4g times less)" % (r["ratio"], 1 / r["ratio"] if r["ratio"] else float("inf"))
    return "%.3g times" % r["ratio"]


def thread_rows(profile):
    """[(role, thread, busy, user, system, samples, [(frame, self %)])] of a profile, busiest first."""
    top = profile.get("threads_top") or {}
    out = []
    for t in profile.get("threads_counters_window") or []:
        key = "%s/%s" % (t["process"], t["thread"])
        tt = top.get(key) or {}
        out.append((t["process"], t["thread"], t.get("busy", 0.0), t.get("user", 0.0), t.get("system", 0.0), tt.get("samples", 0), [tuple(x) for x in (tt.get("self") or [])[:3]]))
    return sorted(out, key=lambda r: (-r[2], r[0], r[1]))


def render(m, profiles, rule_notes=()):
    jobs = all_jobs(profiles)
    lines = []
    out = lines.append
    out("# Ranked bottlenecks")
    out("")
    out("The rule: per probe pair the median over the takes of the base job and of the probe in the pair's metric; ratio = probe over base; factor = the larger of the "
        "ratio and its inverse. Rates rank before sizes; in the rates the pairs whose base job is a point of a request/response sweep (the primary workload) come first, "
        "then the factor, largest first; a bottleneck takes the best of its pairs. A job in no pair has no rank and is listed with its own evidence below. "
        "Metrics: data datagrams per second of the counter window (`window_rates.stat`), messages per second of the counter window (the receiving process's `msgs_per_s`), "
        "the largest resident size of the requester. Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles` (`python3 tools/profile/profile.py rates <DATA>/profiles/<job>*` for the rates of a family).")
    out("")
    if not jobs:
        out("No profile job in this directory: nothing to rank.")
        return "\n".join(lines) + "\n"
    rows = pair_rows(m, profiles)
    present = [r for r in rows if job_folders(profiles, r["base"]) or job_folders(profiles, r["probe"])]
    out("## Ranking by probe pairs")
    out("")
    out("| rank | bottleneck | base -> probe | metric | base | probe | ratio | takes (base, probe) | primary workload |")
    out("| --- | --- | --- | --- | --- | --- | --- | --- | --- |")
    rank = 0
    unmeasured = []
    for ident, rs in bottleneck_order(present):
        measured = [r for r in rs if r["factor"] is not None]
        if not measured:
            unmeasured.append((ident, rs))
            continue
        rank += 1
        for n, r in enumerate(sorted(measured, key=lambda r: (-r["factor"], r["probe"]))):
            out("| %s | %s | `%s` -> `%s` | %s | %s | %s | %s | %d, %d | %s |" % (rank if n == 0 else "", ident if n == 0 else "", r["base"], r["probe"], r["metric"],
                                                                                    fmt(r["base_value"]), fmt(r["probe_value"]), ratio_text(r), r["takes"][0], r["takes"][1],
                                                                                    "yes" if r["primary"] else "no"))
    for ident, rs in unmeasured:
        for r in rs:
            out("| - | %s | `%s` -> `%s` | %s | not measured | | | | %s |" % (ident, r["base"], r["probe"], r["metric"], "yes" if r["primary"] else "no"))
    if not present:
        out("| - | no probe pair has a job in this directory | | | | | | | |")
    out("")
    paired = {r["base"] for r in rows} | {r["probe"] for r in rows}
    loose = [j for j in jobs if j not in paired]
    out("## Jobs in no probe pair (the profile's own evidence)")
    out("")
    if loose:
        out("| job | kind | busiest thread | busy | its leading self frames (share of its samples, %) |")
        out("| --- | --- | --- | --- | --- |")
        for j in loose:
            d = job_folders(profiles, j)[0]
            tr = thread_rows(load(d))
            if tr:
                role, thread, busy, _u, _s, _n, frames = tr[0]
                out("| `%s` | %s | %s/%s | %.2f | %s |" % (j, "auto" if j.startswith("auto-") else "fixed", role, thread, busy, "; ".join("%s %.1f" % f for f in frames) or "-"))
            else:
                out("| `%s` | %s | - | - | no thread data |" % (j, "auto" if j.startswith("auto-") else "fixed"))
    else:
        out("None: every job of this directory is a base or a probe of a pair.")
    out("")
    if rule_notes:
        out("## The profile selection rule over this directory's data")
        out("")
        for n in rule_notes:
            out("* " + n)
        out("")
    out("## Share by thread and function, per configuration")
    out("")
    out("Busy share of one CPU over the counter window (user + system), the samples the thread has in the profile and its three leading self frames (percent of those samples). "
        "Source: `profile.json` of the first take of each job; the pictures are `<job>/*.svg`, the whole summary `<job>/summary.txt`.")
    out("")
    out("| job | process | thread | busy | user | system | samples | leading self frames |")
    out("| --- | --- | --- | --- | --- | --- | --- | --- |")
    for j in jobs:
        d = job_folders(profiles, j)[0]
        for role, thread, busy, user, system, samples, frames in thread_rows(load(d)):
            out("| `%s` | %s | %s | %.3f | %.3f | %.3f | %d | %s |" % (j, role, thread, busy, user, system, samples, "; ".join("%s %.1f" % f for f in frames) or "-"))
    return "\n".join(lines) + "\n"
