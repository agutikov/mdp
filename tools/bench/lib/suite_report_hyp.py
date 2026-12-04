"""The crossover table and the hypothesis evidence tables of the report (`suite_report.py crossovers RUNS`, `suite_report.py hypotheses RUNS`).

Crossovers (the rule is printed with the table). For a sweep whose varied parameter is a number, the library variant (`unoptimized`, `optimized`) against each
other variant that has counted medians at two or more values in common: the difference of the primary medians, library minus other, at the values in order. Where
the sign of the difference changes between two neighbouring values the crossing is interpolated linearly between those two points:
$x^* = x_i + (x_{i+1} - x_i) \\cdot d_i / (d_i - d_{i+1})$. The interval is what the noise bounds allow: each point's medians may each be off by the point's bound $b_i$
(the larger bound of the two sides: the class's, or a listed point's own), so the crossing is interpolated again with the library's curve raised and the other lowered
by the bound, and with the library's lowered and the other raised; the interval is the span of the three crossings, clipped to the two points around the crossing
(the data say nothing between them). No sign change: "no crossing in the range", with who is ahead where. A difference within the bound of a point is `within noise`
there. Commands: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs` (the medians are those of `tables/<sweep>.csv`).

Hypotheses (the `[[hypothesis]]` entries of the manifest): per hypothesis its stated test, the rows (sweeps and profile jobs) that carry it, what each row shows against
the test, the rows that were not run, and the verdict the rule gives. `not tested` where the rows were not run or no row has a counterfactual.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, BENCH)
from lib import aggregate as ag, suite_report_flags as fl, suite_report_ranking as rk  # noqa: E402

LIBRARY = ("unoptimized", "optimized")
HISTOGRAM_STEP = 12.5   # percent: the width of the buckets the round trip percentiles are read from
CROSSOVER_RULE = (
    "Rule: for a sweep whose varied parameter is a number, the library variant against each other variant with counted medians at two or more values in common: the difference "
    "of the primary medians, library minus other, at the values in order. Where its sign changes between two neighbouring values the crossing is interpolated linearly between "
    "those two points, $x^* = x_i + (x_{i+1} - x_i) \\, d_i / (d_i - d_{i+1})$ (the difference $d$ at the two points). The interval is what the noise bounds allow: each point's medians "
    "may each be off by the point's bound (the larger bound of the two sides: the class's, or a listed point's own), so the crossing is interpolated again with the library's curve raised "
    "and the other lowered by the bound, and with the library's lowered and the other raised; the interval is the span of the three crossings, clipped to the two points around the crossing "
    "(the data say nothing between them). No sign change: `no crossing in the range`, with who is ahead. A ratio within the bound of its point is `within noise` there. "
    "Command: `python3 tools/bench/lib/suite_report.py crossovers <DATA>/runs`; the medians are those of `tables/<sweep>.csv`.")


class Curves:
    """The counted medians of one sweep: {variant: {value text: point}}, the values in order."""

    def __init__(self, runs_dir, name, orientation, noise):
        runs = ag.read_sweep(runs_dir, name, orientation) if os.path.isdir(os.path.join(runs_dir, name)) else []
        self.name, self.noise = name, noise
        self.klass, self.param = fl.klass_param(runs)
        self.points = ag.aggregate(runs) if runs else {}
        self.primary = ag.PRIMARY[self.klass] if self.klass else None
        self.v = {}
        self.values = {}
        for p in self.points.values():
            if self.primary in p["stats"]:
                vt = ag.value_text(self.param, p["value"])
                self.v.setdefault(p["variant"], {})[vt] = p
                self.values[vt] = p["value"]
        self.order = sorted(self.values, key=lambda t: ag.value_key(self.values[t]))

    def numeric(self):
        return bool(self.order) and all(ag.number(self.values[t]) for t in self.order)

    def median(self, variant, vt, metric=None):
        p = self.v.get(variant, {}).get(vt)
        if p is None:
            return None
        st = p["stats"].get(metric or self.primary)
        return st["median"] if st else None

    def bound(self, variant, other, vt):
        """(percent, what): the larger bound of the two sides of a comparison at a value."""
        if self.klass is None:
            return 10.0, "no bound"
        a, aw = fl.point_bound(self.noise, self.name, self.klass, variant, vt)
        b, bw = fl.point_bound(self.noise, self.name, self.klass, other, vt)
        return (a, aw) if a >= b else (b, bw)

    def library(self):
        return [v for v in LIBRARY if v in self.v]


def fmt_x(param, x):
    if param in ag.BYTE_PARAMS and x >= 1024:
        for unit, size in (("GiB", 1 << 30), ("MiB", 1 << 20), ("KiB", 1 << 10)):
            if x >= size:
                return "%.4g %s" % (x / size, unit)
    return "%.4g" % x


def crossing(xs, ds):
    """[(index i, x*)]: the crossings of the piecewise linear curve through (xs, ds), between neighbouring points whose difference changes sign
    (a zero is a crossing at that point)."""
    out = []
    for i in range(len(xs) - 1):
        u, w = ds[i], ds[i + 1]
        if u == 0 and (i == 0 or ds[i - 1] != 0):
            out.append((i, xs[i]))
        elif u * w < 0:
            out.append((i, xs[i] + (xs[i + 1] - xs[i]) * u / (u - w)))
    return out


def clipped(x0, x1, u, w):
    """The crossing of a segment, clipped to the segment: (x, True when it was outside and had to be clipped)."""
    if u * w < 0:
        return x0 + (x1 - x0) * u / (u - w), False
    if u == 0:
        return x0, False
    if w == 0:
        return x1, False
    return None, True


def interval(xs, d_lo, d_hi, i, d, bounds):
    """(low, high, note) of the crossing in the segment i for the centre difference `d`: the three curves (centre, library raised, library lowered)."""
    out, clip = [], False
    for curve in (d, d_hi, d_lo):
        x, c = clipped(xs[i], xs[i + 1], curve[i], curve[i + 1])
        if x is None:
            # the curve does not change sign inside the segment: its crossing is outside, on the side the sign tells
            x = xs[i] if (curve[i] > 0) == (d[i + 1] > 0) else xs[i + 1]
            clip = True
        out.append(x)
    return min(out), max(out), clip


def table_for(c, lib, other):
    """(lines of the point table, lines of the crossing table) of one library variant against one other."""
    xs, rows = [], []
    for vt in c.order:
        a, b = c.median(lib, vt), c.median(other, vt)
        if a is None or b is None or b == 0:
            continue
        pct, what = c.bound(lib, other, vt)
        xs.append(float(c.values[vt]))
        rows.append((vt, a, b, pct, what))
    pts = []
    for vt, a, b, pct, what in rows:
        ratio = a / b
        rel = "within noise" if abs(ratio - 1) * 100 <= pct else ("ahead" if ratio > 1 else "behind")
        pts.append("| %s | %.6g | %.6g | %.3f | %.0f %% (%s) | %s |" % (vt, a, b, ratio, pct, what, rel))
    cross = []
    if len(rows) >= 2:
        d = [a - b for _v, a, b, _p, _w in rows]
        d_hi = [a * (1 + p / 100) - b * (1 - p / 100) for _v, a, b, p, _w in rows]
        d_lo = [a * (1 - p / 100) - b * (1 + p / 100) for _v, a, b, p, _w in rows]
        found = crossing(xs, d)
        for i, x in found:
            lo, hi, clip = interval(xs, d_lo, d_hi, i, d, rows)
            direction = "ahead from here up" if d[i + 1] > 0 else "behind from here up"
            cross.append("| %s | between %s and %s | %s | %s .. %s%s | %s |" % (lib + " against " + other, rows[i][0], rows[i + 1][0], fmt_x(c.param, x), fmt_x(c.param, lo), fmt_x(c.param, hi),
                                                                                 " (clipped to the two points)" if clip else "", direction))
        if not found:
            sides = {"ahead" if x > 0 else "behind" for x in d if x != 0}
            where = "ahead at every value" if sides == {"ahead"} else ("behind at every value" if sides == {"behind"} else "level")
            cross.append("| %s | no crossing in the range %s .. %s | - | - | %s |" % (lib + " against " + other, rows[0][0], rows[-1][0], where))
    return pts, cross


def crossovers_report(runs_dir, sweeps, noise_file=None, orientation=True):
    noise = fl.load_noise(noise_file)
    lines = ["# Crossover points", "", CROSSOVER_RULE, ""]
    done = 0
    for sweep in sweeps:
        c = Curves(runs_dir, sweep, orientation, noise)
        lines.append("## `%s`" % sweep)
        lines.append("")
        if not c.order:
            lines += ["No counted run in this directory: not run.", ""]
            continue
        if not c.numeric():
            lines += ["The varied parameter (`%s`) has values that are not numbers: no crossover is computed." % c.param, ""]
            continue
        libs = c.library()
        others = [v for v in sorted(c.v) if v not in LIBRARY and v != "original"]
        if not libs or not others:
            lines += ["The sweep has no library variant with numbers or no other variant to cross: nothing to compare.", ""]
            continue
        cross_all, tables = [], []
        for lib in libs:
            for other in others:
                pts, cross = table_for(c, lib, other)
                if not pts:
                    continue
                tables.append((lib, other, pts))
                cross_all += cross
        lines.append("Class `%s`, primary metric `%s`, parameter `%s`." % (c.klass, c.primary, c.param))
        lines.append("")
        if cross_all:
            lines += ["| pair | where | crossing at (%s) | interval the noise bounds allow | what it means |" % c.param, "| --- | --- | --- | --- | --- |"] + cross_all + [""]
            done += 1
        for lib, other, pts in tables:
            lines += ["### %s against %s, point by point" % (lib, other), "", "| %s | %s median | %s median | ratio | noise bound | relation |" % (c.param, lib, other),
                      "| --- | --- | --- | --- | --- | --- |"] + pts + [""]
    return "\n".join(lines) + "\n", done


# ------------------------------------------------------------------------------------------------------------------------ hypotheses

def ratio_rows(c, lib, other, metric=None, invert=False):
    out = []
    for vt in c.order:
        a, b = c.median(lib, vt, metric), c.median(other, vt, metric)
        if a is None or b is None or b == 0:
            continue
        pct, _w = c.bound(lib, other, vt)
        r = a / b
        out.append((vt, r, pct, "within noise" if abs(r - 1) * 100 <= pct else ("above" if r > 1 else "below")))
    return out


def summarize(rows, up_word="ahead", down_word="behind"):
    ahead = [r for r in rows if r[3] == "above"]
    behind = [r for r in rows if r[3] == "below"]
    level = [r for r in rows if r[3] == "within noise"]
    return ahead, level, behind


def h1(m, ctx, hyp):
    lines, results = [], []
    for sw in hyp["items"]:
        if sw.startswith("profile-"):
            continue
        c = ctx.curves(sw)
        if not c.order:
            lines.append("| `%s` | not run | | not tested |" % sw)
            continue
        libs = c.library()
        if not libs or "tcp_framed" not in c.v:
            lines.append("| `%s` | no library or no `tcp_framed` numbers | | not compared |" % sw)
            continue
        rows = ratio_rows(c, libs[0], "tcp_framed")
        ahead, level, behind = summarize(rows)
        best = max(rows, key=lambda r: r[1]) if rows else None
        lines.append("| `%s` | class %s: %s over `tcp_framed` at %d points | ahead at %d (%s), within noise at %d, behind at %d%s | %s |" % (
            sw, c.klass, libs[0], len(rows), len(ahead), ", ".join("%s %.2f" % (r[0], r[1]) for r in ahead) or "-", len(level), len(behind),
            "; largest ratio %.2f at %s" % (best[1], best[0]) if best else "", "ahead somewhere" if ahead else "not ahead"))
        results.append((sw, c.klass, bool(ahead)))
    return lines, results


class Ctx:
    def __init__(self, runs_dir, noise, orientation, profiles, m):
        self.runs_dir, self.noise, self.orientation, self.profiles, self.m = runs_dir, noise, orientation, profiles, m
        self._c = {}

    def curves(self, sweep):
        if sweep not in self._c:
            self._c[sweep] = Curves(self.runs_dir, sweep, self.orientation, self.noise)
        return self._c[sweep]

    def ran(self, sweep):
        return bool(self.curves(sweep).order)


def hypotheses_report(m, runs_dir, noise_file=None, orientation=True, profiles=None):
    noise = fl.load_noise(noise_file)
    ctx = Ctx(runs_dir, noise, orientation, profiles, m)
    items = {i["id"]: i for i in m.items}
    lines = ["# Hypotheses: the evidence of the rows", "",
             "Each hypothesis has a stated test and the rows that carry it. A row is `not run` when its sweep has no counted run in this directory; a hypothesis whose rows were not run "
             "is `not tested`. The verdict of a hypothesis is the rule's result over the rows that ran; the curated reading of the baseline build is in the annotations of this section. "
             "Command: `python3 tools/bench/lib/suite_report.py hypotheses <DATA>/runs`.", ""]
    for hyp in m.hypotheses:
        hid = hyp["id"]
        lines += ["## %s: %s" % (hid, hyp["statement"]), ""]
        notrun = [s for s in hyp.get("not_tested_without", []) if not ctx.ran(s)]
        sweeps = [s for s in hyp["items"] if not s.startswith("profile-")]
        jobs = [s[len("profile-"):] for s in hyp["items"] if s.startswith("profile-")]
        verdict = None
        body = []
        if hid == "H1":
            lines += ["Test: the library's median is above framed TCP's by more than the noise bound at some point of a workload class, in a request/response or a one-way row.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            ev, res = h1(m, ctx, hyp)
            body += ev
            ahead_classes = sorted({k for _s, k, a in res if a})
            tested = sorted({k for _s, k, _a in res})
            if not res:
                verdict = "not tested: no row ran"
            elif ahead_classes:
                verdict = "ahead of framed TCP at some point in %s; not ahead in %s (classes tested: %s)" % (
                    ", ".join(ahead_classes), ", ".join(k for k in tested if k not in ahead_classes) or "no other class tested", ", ".join(tested))
            else:
                verdict = "not ahead of framed TCP at any point of the classes tested (%s)" % ", ".join(tested)
        elif hid == "H3":
            lines += ["Test: the cost of the separate delivered confirmation (a probe that repeats it once) against the default, and the confirmation state a row holds; the benefit (resource control with and without) has no counterfactual row.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            seen = False
            for job in jobs:
                rows = [r for r in rk.pair_rows(m, profiles) if r["probe"] == job and r["ratio"] is not None] if profiles else []
                if rows:
                    seen = True
                    r = rows[0]
                    body.append("| `profile-%s` | the probe of %s against `%s` | %s %s -> %s (%s) | cost measured: %s the rate" % (job, r["bottleneck"], r["base"], r["metric"], rk.fmt(r["base_value"]), rk.fmt(r["probe_value"]), rk.ratio_text(r),
                                                                                                                 "raises" if r["ratio"] > 1 else "does not raise"))
                else:
                    body.append("| `profile-%s` | profile job | not run | not tested |" % job)
            for sw in sweeps:
                body.append("| `%s` | %s | %s | %s |" % (sw, "the pending confirmations the responder holds (`scaling.py --state`, `derived/scaling-state.md`)", "run" if ctx.ran(sw) else "not run", "state measured, no counterfactual" if ctx.ran(sw) else "not tested"))
            verdict = "partly: the cost of the second confirmation is measured, the benefit is not tested (no row without it)" if seen else "not tested: the probe rows were not run"
        elif hid == "H4":
            lines += ["Test: with a large transfer beside the requests, the requests' rate stays within the noise bound and their median round trip within one histogram step (about 12 %) of the requests alone at the same loss.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            alone = ctx.curves("reqresp_loss") if ctx.ran("reqresp_loss") else None
            checks = []
            for sw in sweeps:
                c = ctx.curves(sw)
                if not c.order:
                    body.append("| `%s` | not run | | not tested |" % sw)
                    continue
                if sw.startswith("reqresp_mixed") and alone is not None and c.library() and alone.library():
                    lib = c.library()[0]
                    pairs = []
                    for vt in c.order:
                        if vt in alone.v.get(lib, {}):
                            rate = c.median(lib, vt) / alone.median(lib, vt) if alone.median(lib, vt) else None
                            p50 = (c.median(lib, vt, "rtt_p50_us") or 0) / (alone.median(lib, vt, "rtt_p50_us") or 1) if alone.median(lib, vt, "rtt_p50_us") else None
                            pct, _w = c.bound(lib, lib, vt)
                            if rate is not None:
                                pairs.append((vt, rate, p50, pct))
                    if pairs:
                        # a percentile of the round trip is read from histogram buckets of about 12 % steps: one step is the least it can show
                        ok = all(abs(r - 1) * 100 <= p and (q is None or abs(q - 1) * 100 <= max(p, HISTOGRAM_STEP)) for _v, r, q, p in pairs)
                        checks.append(ok)
                        body.append("| `%s` | %s with the transfer over `reqresp_loss` (alone), by loss | %s | %s |" % (
                            sw, lib, "; ".join("loss %s: rate %.3f, median round trip %s" % (v, r, "%.3f" % q if q is not None else "-") for v, r, q, _p in pairs),
                            "within noise at every common loss" if ok else "outside the bound somewhere (the transfer costs the requests)"))
                        continue
                body.append("| `%s` | %s | present (%d values) | evidence in `derived/` (`extras`, `stalls`, `recovery`) |" % (sw, "the requests under loss" if sw == "reqresp_loss" else "see the derived tables", len(c.order)))
            if checks:
                verdict = "at the common loss values the requests beside a transfer are within noise of the requests alone in %d of %d rows" % (sum(1 for x in checks if x), len(checks))
            elif any(ctx.ran(s) for s in sweeps):
                verdict = "not tested against the transfer rows: the rows that carry the comparison were not run"
            else:
                verdict = "not tested: no row ran"
        elif hid == "H5":
            lines += ["Test: the batched raw datagram path (`udp_mmsg`, 32 a call) is above the unbatched one (`udp_raw`, one a call) in rate and below it in CPU per message, by more than the noise bound.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            verdict = "not tested: no row ran"
            for sw in sweeps:
                c = ctx.curves(sw)
                if not c.order or "udp_mmsg" not in c.v or "udp_raw" not in c.v:
                    body.append("| `%s` | %s | no `udp_mmsg` and `udp_raw` numbers | not tested |" % (sw, "batched over unbatched datagrams" if c.order else "not run"))
                    continue
                rate = ratio_rows(c, "udp_mmsg", "udp_raw")
                cpu = ratio_rows(c, "udp_mmsg", "udp_raw", "cpu_ns_per_unit")
                good = [r for r in rate if r[3] == "above"]
                gcpu = [r for r in cpu if r[3] == "below"]
                body.append("| `%s` | `udp_mmsg` over `udp_raw` | rate %s; CPU per message %s | rate above at %d of %d values, CPU below at %d of %d" % (
                    sw, ", ".join("%s %.2f" % (r[0], r[1]) for r in rate), ", ".join("%s %.2f" % (r[0], r[1]) for r in cpu), len(good), len(rate), len(gcpu), len(cpu)))
                verdict = ("supported for datagram batching (rate above at %d of %d values, CPU per message below at %d of %d); " % (len(good), len(rate), len(gcpu), len(cpu))
                           if good and gcpu else "not supported by the raw datagram rows (rate above at %d of %d values, CPU below at %d of %d); " % (len(good), len(rate), len(gcpu), len(cpu)))
                verdict += "not tested for the library's engine: no sweep has a library variant that varies batching"
        elif hid == "H8":
            lines += ["Test: a kernel-bypass variant against the tuned kernel path. No such variant exists in the sweeps (kernel bypass is out of the PoC): only the kernel side's ceilings are measured.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            for sw in sweeps:
                c = ctx.curves(sw)
                if not c.order:
                    body.append("| `%s` | not run | | not tested |" % sw)
                    continue
                ceil = []
                for v in ("udp_mmsg", "tcp_framed", "iperf_tcp"):
                    if v in c.v:
                        ceil.append("%s %s" % (v, ", ".join("%s %.4g" % (vt, c.median(v, vt)) for vt in c.order if c.median(v, vt) is not None)))
                body.append("| `%s` | the kernel-path ceilings (medians of the primary metric) | %s | ceilings only: no bypass row |" % (sw, "; ".join(ceil) or "no baseline numbers"))
            verdict = "not tested: only the kernel side's ceilings are measured, there is no kernel-bypass row"
        else:
            lines += ["Test: none stated by the suite: no row compares the mechanism with a counterfactual.", ""]
            body += ["| row | what | evidence | against the test |", "| --- | --- | --- | --- |"]
            for sw in sweeps + ["profile-" + j for j in jobs]:
                ran = ctx.ran(sw) if not sw.startswith("profile-") else bool(profiles and rk.job_folders(profiles, sw[len("profile-"):]))
                body.append("| `%s` | the mechanism's cost in this row | %s | not tested (no counterfactual) |" % (sw, "present" if ran else "not run"))
            verdict = "not tested: the mechanism's cost is measured where the rows ran, there is no row without it"
        lines += body
        lines.append("")
        if notrun:
            lines.append("Rows the test needs that were not run: %s%s." % (", ".join("`%s`" % s for s in notrun),
                                                                         "; their commands are in the not-run list" if notrun else ""))
            lines.append("")
        lines.append("**Verdict by the rule: %s.**" % verdict)
        lines.append("")
    return "\n".join(lines) + "\n"
