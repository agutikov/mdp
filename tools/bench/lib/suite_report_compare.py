"""`suite.py compare A B`: two result sets side by side, point by point, against the noise bound.

A result set is a suite data directory (its `report/tables/` and `report/noise.json`, made by `suite.py report`) or a committed results folder (`results/`: a
`<sweep>.csv` per sweep and `noise.json`). The comparison needs no raw runs.

Per point (sweep, variant, value) that both sets have with a counted median of the primary metric: the ratio of B's median to A's, against the bound of the point's
class (the larger of the bounds of the two sets; a point either `noise.json` lists as noisier uses its own: the larger of them), `inside` or `outside`. A point that has
no median on one side, or is in one set only, is counted and named in the summary, not compared. The state of a point is its fingerprint's power profile and governor
and its label (`orientation only` or `result`): points whose states differ between the two sets are not compared (a different governor is a reason, not a finding)
unless `--across-states`, and then they are compared and marked `state differs`. A set taken at the quick scale (never results) is not compared with one taken at the full
scale (the manual baseline, a full data directory) unless `--across-scales` says so; two quick sets, or two full ones, are compared as any.

Exit status: 0 every compared point is inside the bound, 1 at least one is outside, 2 an input is not a result set or the two scales differ.
"""
import csv
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.abspath(os.path.join(HERE, "..")))
from lib import noisebound as nz  # noqa: E402


class NotAResultSet(Exception):
    pass


def state_of(row):
    fp = row.get("fingerprint", "")
    gov = re.search(r"governor ([A-Za-z_-]+)", fp)
    prof = re.search(r"power profile ([A-Za-z_-]+)", fp)
    return "%s, profile=%s, governor=%s" % (row.get("status", "?") if row.get("status") in ("result", "orientation only") else "?", prof.group(1) if prof else "?", gov.group(1) if gov else "?")


class ResultSet:
    def mode(self):
        """How the set was taken: `of the full scale`, `of the quick scale`, with ` in parallel (xN)` when items ran at the same time."""
        return "of the %s scale%s" % (self.scale, " in parallel (x%d)" % self.jobs if self.jobs > 1 else "")

    def __init__(self, path):
        self.path = path
        suite = os.path.join(path, "suite.json")
        self.label = None
        self.scale = "full"
        self.jobs = 1
        if os.path.isfile(suite):
            try:
                with open(suite) as f:
                    doc = json.load(f)
                    self.label = doc["label"]
                    self.scale = doc.get("scale", "full")
                    self.jobs = doc.get("jobs", 1)
            except (OSError, ValueError, KeyError):
                raise NotAResultSet("%s: suite.json is not readable" % path)
            tables, noise = os.path.join(path, "report", "tables"), os.path.join(path, "report", "noise.json")
            if not os.path.isdir(tables):
                raise NotAResultSet("%s: no report/ yet: run `suite.py report %s` first" % (path, path))
        else:
            tables, noise = path, os.path.join(path, "noise.json")
        if not os.path.isdir(tables):
            raise NotAResultSet("%s: not a directory" % path)
        self.rows = {}
        for name in sorted(os.listdir(tables)):
            if not name.endswith(".csv") or name.endswith(".runs.csv") or name.endswith(".compare.csv"):
                continue
            with open(os.path.join(tables, name), newline="") as f:
                rd = csv.DictReader(f)
                if not rd.fieldnames or not {"sweep", "variant", "value", "primary_median", "class"} <= set(rd.fieldnames):
                    continue
                for r in rd:
                    self.rows[(r["sweep"], r["variant"], r["value"])] = r
        if not self.rows:
            raise NotAResultSet("%s: no <sweep>.csv of the report's format" % path)
        self.noise = None
        if os.path.isfile(noise):
            try:
                self.noise = nz.load(noise)
            except nz.NoiseError as e:
                raise NotAResultSet(str(e))
        if self.label is None:
            states = sorted({state_of(r) for r in self.rows.values() if r["primary_median"] != ""})
            self.label = "results folder: " + "; ".join(states)

    def bound(self, key, klass, spread_limit):
        sweep, variant, value = key
        if self.noise is None or klass not in self.noise.classes:
            return spread_limit, "the sweep's spread limit"
        return self.noise.bound(sweep, klass, variant, variant, value)


def compare(a, b, across_states=False):
    """(lines, outside, compared): the text of the comparison and the number of points outside and compared."""
    common = sorted(set(a.rows) & set(b.rows))
    only_a, only_b = sorted(set(a.rows) - set(b.rows)), sorted(set(b.rows) - set(a.rows))
    cmp_rows, nomedian, skipped = [], [], []
    for key in common:
        ra, rb = a.rows[key], b.rows[key]
        if ra["primary_median"] == "" or rb["primary_median"] == "" or float(ra["primary_median"]) == 0:
            nomedian.append(key)
            continue
        sa, sb = state_of(ra), state_of(rb)
        if sa != sb and not across_states:
            skipped.append((key, sa, sb))
            continue
        limit = float(ra.get("spread_limit_percent") or 10)
        ba, wa = a.bound(key, ra["class"], limit)
        bb, wb = b.bound(key, rb["class"], float(rb.get("spread_limit_percent") or 10))
        bound, what = (ba, "A: " + wa) if ba >= bb else (bb, "B: " + wb)
        ratio = float(rb["primary_median"]) / float(ra["primary_median"])
        out = round(abs(ratio - 1) * 100, 6) > bound
        cmp_rows.append((key, float(ra["primary_median"]), float(rb["primary_median"]), ratio, bound, what, out, sa, sb))
    outside = [r for r in cmp_rows if r[6]]
    lines = ["# Comparison of two result sets", "",
             "A: `%s`, label: %s" % (a.path, a.label), "B: `%s`, label: %s" % (b.path, b.label), "",
             "Ratio = B's median over A's, per point, against the noise bound of the point's class (the larger of the two sets' bounds). Outside the bound: |ratio - 1| above it.", ""]
    lines += ["%d common points: %d compared, %d inside the bound, %d outside; %d only in A, %d only in B, %d with no median on a side, %d not compared because their states differ%s." % (
        len(common), len(cmp_rows), len(cmp_rows) - len(outside), len(outside), len(only_a), len(only_b), len(nomedian), len(skipped), " (`--across-states` compares them)" if skipped else ""), ""]
    by_sweep = {}
    for r in cmp_rows:
        s = by_sweep.setdefault(r[0][0], [0, 0])
        s[0] += 1
        s[1] += 1 if r[6] else 0
    lines += ["| sweep | compared | outside |", "| --- | --- | --- |"] + ["| %s | %d | %d |" % (s, n, o) for s, (n, o) in sorted(by_sweep.items())] + [""]
    if outside:
        lines += ["## Points outside the bound", "", "| point | A | B | ratio | bound | state |", "| --- | --- | --- | --- | --- | --- |"]
        for key, va, vb, ratio, bound, what, _o, sa, sb in outside:
            lines.append("| %s | %.6g | %.6g | %.3f | %g %% (%s) | %s |" % ("/".join(key), va, vb, ratio, bound, what, "state differs: A %s, B %s" % (sa, sb) if sa != sb else "same state"))
        lines.append("")
    if skipped:
        lines += ["## Not compared: the states differ", "", "| point | A | B |", "| --- | --- | --- |"] + ["| %s | %s | %s |" % ("/".join(k), sa, sb) for k, sa, sb in skipped] + [""]
    for title, keys in (("Only in A", only_a), ("Only in B", only_b), ("No median on a side", nomedian)):
        if keys:
            lines += ["## %s" % title, ""] + ["* `%s`" % "/".join(k) for k in keys] + [""]
    lines += ["## Every compared point", "", "| point | A | B | ratio | bound | inside |", "| --- | --- | --- | --- | --- | --- |"]
    for key, va, vb, ratio, bound, what, out, sa, sb in cmp_rows:
        lines.append("| %s | %.6g | %.6g | %.3f | %g %% | %s |" % ("/".join(key), va, vb, ratio, bound, "no" if out else "yes"))
    return lines, len(outside), len(cmp_rows)


def main(a_path, b_path, out=None, across_states=False, across_scales=False):
    try:
        a, b = ResultSet(a_path), ResultSet(b_path)
    except NotAResultSet as e:
        print("suite: compare: %s" % e, file=sys.stderr)
        return 2
    if a.mode() != b.mode() and not across_scales:
        print("suite: compare: A is %s and B is %s: quick numbers are shortened runs and parallel numbers were taken beside other items, never results, and are not compared with "
              "numbers taken another way (`--across-scales` compares them, marked)" % (a.mode(), b.mode()), file=sys.stderr)
        return 2
    lines, outside, compared = compare(a, b, across_states)
    if a.mode() != b.mode():
        lines[2:2] = ["**Taken differently: A is %s, B is %s. Quick numbers are shortened runs and parallel numbers were taken beside other items: never results.**" % (a.mode(), b.mode()), ""]
    text = "\n".join(lines) + "\n"
    if out:
        with open(out, "w") as f:
            f.write(text)
        print("compare: %d points compared, %d outside the bound (written to %s)" % (compared, outside, out))
    else:
        sys.stdout.write(text)
    return 1 if outside else 0
