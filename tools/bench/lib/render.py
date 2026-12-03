"""Tables of the report: CSV and markdown pages, as bytes, from the aggregated points.

Nothing here reads a clock or the host: the same runs give the same bytes. Orderings are fixed (sweep name, variant, the value
order of aggregate.value_key); numbers are written with fixed formats.
"""
import csv
import io
import json
import os

from . import aggregate as ag

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
SWEEP_DIR = os.path.join("tools", "bench", "sweeps")
DEFAULT_SPREAD = ("range_over_median", 10.0)
STAT_WORD = {"range_over_median": "range / median", "iqr_over_median": "IQR / median"}
ORIENTATION_TEXT = ("ORIENTATION ONLY: at least one run in the numbers below was taken off mains power or outside the performance "
                    "profile, or with the --quick override. These are not results.")


def sweep_info(name):
    """(file, statistic, limit percent, note): the sweep file and the spread its repeats are held to (its `[spread]` table)."""
    rel = os.path.join(SWEEP_DIR, name + ".toml")
    path = os.path.join(ROOT, rel)
    if not os.path.exists(path):
        return "(no sweep file)", DEFAULT_SPREAD[0], DEFAULT_SPREAD[1], "no sweep file of this name: default %g %% %s" % (
            DEFAULT_SPREAD[1], STAT_WORD[DEFAULT_SPREAD[0]])
    import tomllib
    import re
    with open(path, "rb") as f:
        doc = tomllib.load(f)
    sp = doc.get("spread", {})
    m = re.fullmatch(r"\s*(\d+(?:\.\d+)?)\s*%?\s*", str(sp.get("limit", "")))
    return rel, sp.get("statistic", DEFAULT_SPREAD[0]), float(m.group(1)) if m else DEFAULT_SPREAD[1], ""


def num(x):
    if x is None:
        return ""
    return "%.9g" % x


def fmt(x):
    if x is None:
        return "-"
    a = abs(x)
    if a >= 1000:
        return "%.0f" % x
    if a >= 100:
        return "%.1f" % x
    return "%.4g" % x


def pct(x):
    return "-" if x is None else "%.1f%%" % (100 * x)


def csv_bytes(header, rows):
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(header)
    w.writerows(rows)
    return out.getvalue().encode()


def md_table(header, rows):
    lines = ["| " + " | ".join(header) + " |", "| " + " | ".join("---" for _ in header) + " |"]
    for r in rows:
        lines.append("| " + " | ".join(str(c).replace("|", "/") for c in r) + " |")
    return "\n".join(lines) + "\n"


def one_line(text):
    return " ".join(str(text).split())


# ---------------------------------------------------------------------------------------------------------- fingerprints
def fingerprint_groups(runs):
    """[(fingerprint, runs)] of the runs that carry one, in the order of the fingerprint text."""
    groups = {}
    for r in runs:
        fp = r["fingerprint"]
        if fp is not None:
            groups.setdefault(fp["text"] + "|" + dict(fp["fields"]).get("label", ""), []).append(r)
    return [(g[0]["fingerprint"], g) for _k, g in sorted(groups.items())]


def fingerprint_block(runs, what):
    """The block at the top of a page: what the runs read ran on."""
    groups = fingerprint_groups(runs)
    out = ["## Environment fingerprint\n", "%s.\n" % what]
    if not groups:
        out.append("No run of this page has a readable fingerprint.\n")
        return "\n".join(out)
    for fp, g in groups:
        commits = sorted({r["commit"][:12] for r in g})
        out.append(md_table(["field", "value"], [(k, v) for k, v in fp["fields"]] + [("commit", ", ".join(commits)), ("runs", len(g))]))
    return "\n".join(out)


def any_orientation(points):
    return any(p["orientation"] for p in points)


# -------------------------------------------------------------------------------------------------------------- one sweep
class Sweep:
    def __init__(self, name, runs, orientation_mode, reference=None, bound=None, noise=None):
        self.name = name
        self.runs = runs
        self.orientation_mode = orientation_mode
        self.points = ag.aggregate(runs)
        classes = sorted({r["bench"]["class"] for r in runs if r["bench"]})
        self.klass = classes[0] if classes else None
        params = sorted({r["bench"]["parameter"] for r in runs if r["bench"]})
        self.param = params[0] if params else "value"
        self.file, self.statistic, self.limit, self.spread_note = sweep_info(name)
        self.reference = reference or ag.reference_variant(self.points)
        self.noise = noise
        self.bound, self.bound_source = self.limit, "the sweep's spread limit (no measured noise bound)"
        if bound is not None:
            self.bound, self.bound_source = bound, "--noise-bound"
        elif noise is not None and self.klass:
            self.bound, self.bound_source = noise.classes[self.klass], "measured, class %s" % self.klass
        self.ordered = ag.ordered(self.points)
        self.counts = {k: sum(1 for r in runs if r["kind"] == k) for k in ("used", "excluded", "not run", "damaged")}
        self.orientation = any_orientation(self.ordered)
        self.compared = ag.compare(self.points, self.klass, self.reference, self.bound_of(), self.statistic) if self.klass and self.reference else []

    def bound_of(self):
        """The bound of a comparison: a percent, or (measured) a function of the point: the class's, or a listed point's own."""
        if self.noise is None or self.bound_source == "--noise-bound" or not self.klass:
            return self.bound
        return lambda variant, reference, value: self.noise.bound(self.name, self.klass, variant, reference, ag.value_text(self.param, value))

    def primary(self):
        return ag.PRIMARY[self.klass]

    def problems(self):
        return [(r["folder"], "; ".join(r["reasons"])) for r in self.runs if r["kind"] == "damaged"]


def point_status(p):
    return p["status"]


def points_csv(sw):
    header = ["sweep", "class", "parameter", "value", "variant", "status", "eligible", "runs", "runs_used", "runs_excluded", "runs_not_run",
              "repeats", "commit", "sweep_file", "fingerprint", "primary", "primary_median", "spread_range_over_median",
              "spread_iqr_over_median", "spread_limit_percent", "spread_statistic", "spread_within_limit"]
    for name, _u, _w in ag.METRICS:
        header += ["%s_%s" % (name, k) for k in ("median", "min", "max", "q1", "q3")]
    rows = []
    primary = sw.primary() if sw.klass else None
    for p in sw.ordered:
        st = p["stats"].get(primary)
        rng, iqr = ag.spread_of(st, "range_over_median"), ag.spread_of(st, "iqr_over_median")
        mine = ag.spread_of(st, sw.statistic)
        within = "" if mine is None else ("yes" if 100 * mine <= sw.limit else "no")
        row = [sw.name, sw.klass, sw.param, ag.value_text(sw.param, p["value"]), p["variant"], p["status"],
               "yes" if p["status"] == "result" else "no", len(p["runs"]), len(p["used"]), len(p["excluded"]), len(p["not_run"]),
               st["n"] if st else 0, "+".join(p["commits"]), sw.file, " + ".join(p["fingerprints"]), primary,
               num(st["median"]) if st else "", num(rng), num(iqr), "%g" % sw.limit, sw.statistic, within]
        for name, _u, _w in ag.METRICS:
            s = p["stats"].get(name)
            row += [num(s[k]) if s else "" for k in ("median", "min", "max", "q1", "q3")]
        rows.append(row)
    return csv_bytes(header, rows)


def runs_csv(sw):
    header = ["sweep", "run_id", "variant", "parameter", "value", "repeat", "state", "kind", "orientation_only", "commit", "reasons"]
    header += [m[0] for m in ag.METRICS]
    rows = []
    for r in sorted(sw.runs, key=lambda r: (r["folder"])):
        b = r["bench"] or {}
        m = r["metrics"] or {}
        rows.append([sw.name, b.get("run_id", r["folder"]), b.get("variant", ""), b.get("parameter", ""),
                     ag.value_text(b.get("parameter", ""), b["value"]) if b else "", b.get("repeat", ""), r["state"] or "",
                     r["kind"], "yes" if r["orientation"] else "no", (r["commit"] or "")[:12], " | ".join(one_line(x) for x in r["reasons"])]
                    + [num(m.get(name)) for name, _u, _w in ag.METRICS])
    return csv_bytes(header, rows)


def compare_csv(sw):
    header = ["sweep", "parameter", "value", "variant", "reference", "ratio", "within_noise", "noise_bound_percent", "noise_bound_source", "spread", "reference_spread",
              "spread_statistic", "repeats", "reference_repeats", "status"]
    rows = []
    for c in sw.compared:
        rows.append([sw.name, sw.param, ag.value_text(sw.param, c["value"]), c["variant"], c["reference"], num(c["ratio"]),
                     "yes" if c["within_noise"] else "no", "%g" % c["bound"], c["bound_what"] or sw.bound_source, num(c["spread"]), num(c["reference_spread"]), sw.statistic,
                     c["n"], c["reference_n"], "orientation only" if c["orientation"] else "result"])
    return csv_bytes(header, rows)


def sweep_page(sw, plot_kinds):
    klass = sw.klass or "unknown"
    out = ["# %s\n" % sw.name]
    out.append("Class `%s`; sweep file `%s`; varied parameter `%s`; primary metric %s.\n" % (
        klass, sw.file, sw.param, "`%s` (%s)" % (sw.primary(), dict((m[0], m[1]) for m in ag.METRICS)[sw.primary()]) if sw.klass else "none"))
    mode = "orientation numbers included (`--orientation`)" if sw.orientation_mode else "results only"
    out.append("Mode: %s. Runs: %d in the numbers, %d excluded, %d not run, %d damaged.\n" % (
        mode, sw.counts["used"], sw.counts["excluded"], sw.counts["not run"], sw.counts["damaged"]))
    if sw.orientation:
        out.append("> **%s**\n" % ORIENTATION_TEXT)
    used = [r for r in sw.runs if r["kind"] == "used"]
    out.append(fingerprint_block(used or sw.runs, "What the runs in the numbers ran on" if used else "No run is in the numbers; what the runs read ran on"))
    out.append("## Points\n")
    out.append("One row per variant and value: the median of the repeats that count, their smallest and largest, the interquartile range, "
               "and the spread by the sweep's own statistic (%s, limit %g %%)%s. A point with no eligible run has no numbers.\n" % (
                   STAT_WORD.get(sw.statistic, sw.statistic), sw.limit, (" [" + sw.spread_note + "]") if sw.spread_note else ""))
    if sw.klass:
        pm = sw.primary()
        rows = []
        for p in sw.ordered:
            st = p["stats"].get(pm)
            sp = ag.spread_of(st, sw.statistic)
            lat = [p["stats"].get(k) for k in ("rtt_p50_us", "rtt_p99_us", "rtt_p999_us")]
            cpu = p["stats"].get("cpu_ns_per_byte" if sw.klass == "bulk" else "cpu_ns_per_unit")
            rows.append([ag.value_text(sw.param, p["value"]), p["variant"], p["status"],
                         "%d / %d" % (len(p["used"]), len(p["runs"])), fmt(st["median"]) if st else "-",
                         ("%s .. %s" % (fmt(st["min"]), fmt(st["max"]))) if st else "-",
                         ("%s .. %s" % (fmt(st["q1"]), fmt(st["q3"]))) if st else "-", pct(sp)] +
                        [fmt(x["median"]) if x else "-" for x in lat] + [fmt(cpu["median"]) if cpu else "-", ", ".join(p["commits"]) or "-"])
        out.append(md_table(["value", "variant", "status", "runs used / read", "median", "min .. max", "IQR (q1 .. q3)", "spread", "rtt p50 us",
                             "rtt p99 us", "rtt p99.9 us", "cpu ns per %s" % ("byte" if sw.klass == "bulk" else ag.UNIT_WORD[sw.klass]), "commit"], rows))
        out.append("Median, min, max and IQR are of `%s`. Every column is in `%s.csv`.\n" % (pm, sw.name))
    out.append("## Comparison with the reference variant\n")
    if sw.compared:
        if sw.noise is not None and sw.bound_source != "--noise-bound":
            out.append("Ratio of the medians of `%s` against `%s` at the same value. A ratio within the measured noise bound of 1 is printed as "
                       "\"within noise\": %g %% for class `%s`, or the larger bound of a point that `noise.json` lists as noisier than its class "
                       "(the column `bound`). The bound was taken: %s.\n" % (sw.primary(), sw.reference, sw.bound, sw.klass, sw.noise.state))
        else:
            out.append("Ratio of the medians of `%s` against `%s` at the same value. A ratio within %g %% of 1 (%s) is printed as "
                       "\"within noise\".\n" % (sw.primary(), sw.reference, sw.bound, sw.bound_source))
        out.append(md_table(["value", "variant", "against", "ratio", "bound", "spread (variant)", "spread (reference)", "verdict"],
                            [[ag.value_text(sw.param, c["value"]), c["variant"], c["reference"], "%.3f" % c["ratio"], "%g %%" % c["bound"], pct(c["spread"]),
                              pct(c["reference_spread"]), ("within noise" if c["within_noise"] else ("higher" if c["ratio"] > 1 else "lower"))
                              + (" (orientation only)" if c["orientation"] else "")] for c in sw.compared]))
    else:
        out.append("No variant has numbers beside a reference at the same value.\n")
    out.append("## Runs not in the numbers\n")
    rest = [r for r in sorted(sw.runs, key=lambda r: r["folder"]) if r["kind"] != "used"]
    if rest:
        out.append("Listed, never hidden, never in a median.\n")
        out.append(md_table(["run", "kind", "reasons"], [[r["folder"], r["kind"], "; ".join(one_line(x) for x in r["reasons"])] for r in rest]))
    else:
        out.append("None: every run read is in the numbers.\n")
    if plot_kinds:
        out.append("## Plots\n")
        for kind in plot_kinds:
            out.append("![%s %s](plots/%s.%s.svg)\n" % (sw.name, kind, sw.name, kind))
            out.append("Source: `plots/%s.%s.plot.json`.\n" % (sw.name, kind))
    return ("\n".join(out)).encode()


# ---------------------------------------------------------------------------------------------------------- class pages
def class_page(klass, sweeps):
    out = ["# Class `%s`\n" % klass]
    out.append("Sweeps of this class only: a class has its own primary metric (`%s`) and its own axes; the classes `reqresp`, `iops` and "
               "`bulk` never share a table cell or an axis.\n" % ag.PRIMARY[klass])
    pts = [p for sw in sweeps for p in sw.ordered]
    if any_orientation(pts):
        out.append("> **%s**\n" % ORIENTATION_TEXT)
    used = [r for sw in sweeps for r in sw.runs if r["kind"] == "used"]
    out.append(fingerprint_block(used or [r for sw in sweeps for r in sw.runs], "What the runs in the numbers ran on"))
    for sw in sweeps:
        out.append("## %s\n" % sw.name)
        out.append("Parameter `%s`; median of `%s` with the spread (%s) in brackets; `*` marks a point with orientation-only runs; `-` no numbers. "
                   "Full page: [%s.md](%s.md).\n" % (sw.param, sw.primary(), STAT_WORD.get(sw.statistic, sw.statistic), sw.name, sw.name))
        variants = sorted({p["variant"] for p in sw.ordered})
        values = sorted({json.dumps(p["value"]) for p in sw.ordered}, key=lambda v: ag.value_key(json.loads(v)))
        by = {(p["variant"], json.dumps(p["value"])): p for p in sw.ordered}
        rows = []
        for v in values:
            row = [ag.value_text(sw.param, json.loads(v))]
            for var in variants:
                p = by.get((var, v))
                st = p["stats"].get(sw.primary()) if p else None
                if st is None:
                    row.append("-")
                else:
                    sp = ag.spread_of(st, sw.statistic)
                    row.append("%s (%s)%s" % (fmt(st["median"]), pct(sp), "*" if p["orientation"] else ""))
            rows.append(row)
        out.append(md_table([sw.param] + variants, rows))
    return ("\n".join(out)).encode()


def index_page(sweeps, problems, orientation_mode):
    out = ["# Benchmark report\n"]
    out.append("Generated by `tools/bench/report.py` from raw runs (`runs/<sweep>/<run-id>/`): the same runs give the same files, byte for byte "
               "(`tools/bench/report.py RUNS --out DIR --check`). Mode: %s.\n" % (
                   "orientation numbers included (`--orientation`)" if orientation_mode else "results only"))
    pts = [p for sw in sweeps for p in sw.ordered]
    if any_orientation(pts):
        out.append("> **%s**\n" % ORIENTATION_TEXT)
    out.append(fingerprint_block([r for sw in sweeps for r in sw.runs if r["kind"] == "used"] or [r for sw in sweeps for r in sw.runs],
                                 "What the runs in the numbers ran on"))
    out.append("## Sweeps\n")
    rows = []
    for sw in sweeps:
        rows.append(["[%s](%s.md)" % (sw.name, sw.name), sw.klass or "-", sw.param, len(sw.ordered), sw.counts["used"], sw.counts["excluded"],
                     sw.counts["not run"], sw.counts["damaged"], ", ".join(sorted({p["status"] for p in sw.ordered})) or "-"])
    out.append(md_table(["sweep", "class", "parameter", "points", "runs used", "excluded", "not run", "damaged", "point status"], rows))
    classes = sorted({sw.klass for sw in sweeps if sw.klass})
    if classes:
        out.append("Class pages: " + ", ".join("[%s](class-%s.md)" % (c, c) for c in classes) + ".\n")
    out.append("## Rules\n")
    out.append("* A run is in the numbers only when it has no flag and no failed verdict; a run taken off mains power or outside the "
               "performance profile, or with `--quick`, is excluded (listed on the sweep's page) unless `--orientation` asks for it, and then "
               "every table and plot that holds one says \"orientation only\".\n"
               "* Median, minimum, maximum and the quartiles (linear interpolation) are of the repeats that count; a point with one repeat "
               "has no spread.\n"
               "* Round-trip percentiles of a point with several load sources are the worst source's; throughput is the sum of the sources; "
               "CPU is the user plus system time of every process but the background transfer, per request (`reqresp`) or per message sent.\n")
    if problems:
        out.append("## Damaged run records\n")
        out.append("These runs are complete in their status but their record cannot be read as a run. They are in no number.\n")
        out.append(md_table(["sweep", "run", "problem"], [[s, r, p] for s, r, p in problems]))
    return ("\n".join(out)).encode()
