#!/usr/bin/env python3
"""check_findings.py: the findings register is consistent with the witnesses and with a report's limitation list.

    tools/check_findings.py [--register FILE] [--witnesses DIR] [--report FILE]

Register rows are `| [F-NNN](file.md) | topic | kind | status |` (plans/m0-poc/findings/README.md). A finding is *unresolved* when
its status says `open`, or does not say one of fixed, done, implemented, refuted, explained. Checks:

  * every row links a file that exists, and the register has no id twice;
  * every unresolved finding has a witness directory (`DIR/F-NNN`, not empty);
  * with --report: the report's limitation table (the rows under a heading that contains "Limitations and defects", cells
    separated by `|`) has a finding id in the first cell of every row, each id is in the register, and every unresolved finding
    of the register is in the table.

Exit status 0 holds, 1 not (each failure printed).
"""
import argparse
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
ROW = re.compile(r"^\|\s*\[(F-\d+)\]\(([^)]+)\)\s*\|(.*)\|\s*$")
RESOLVED = re.compile(r"\b(fixed|done|implemented|refuted|explained)\b")
HEADING = "limitations and defects"


def read_register(path):
    """[(id, link, kind, status)] in file order."""
    rows = []
    for line in open(path, encoding="utf8"):
        m = ROW.match(line.rstrip("\n"))
        if m:
            cells = [c.strip() for c in m.group(3).split("|")]
            rows.append((m.group(1), m.group(2), cells[1] if len(cells) > 1 else "", cells[-1]))
    return rows


def unresolved(status):
    low = status.lower()
    return re.search(r"\bopen\b", low) is not None or RESOLVED.search(low) is None


def limitation_ids(report):
    """(ids in first cells, rows whose first cell is not an id) of the limitation table of a report."""
    ids, bad = [], []
    in_section = False
    for line in open(report, encoding="utf8"):
        if line.startswith("#"):
            in_section = HEADING in line.lower()
            continue
        if in_section and line.startswith("|"):
            first = line.strip().strip("|").split("|")[0].strip()
            if re.fullmatch(r"-+|:?-+:?", first) or first.lower() in ("id", "finding"):
                continue
            m = re.fullmatch(r"F-\d+", first)
            (ids if m else bad).append(first if m else line.strip()[:60])
    return ids, bad


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--register", default=os.path.join(ROOT, "plans", "m0-poc", "findings", "README.md"))
    ap.add_argument("--witnesses", default=os.path.join(ROOT, "tools", "witnesses"))
    ap.add_argument("--report", default=None)
    a = ap.parse_args(argv)
    fail = []
    rows = read_register(a.register)
    if not rows:
        fail.append("no finding row in %s" % a.register)
    seen = set()
    base = os.path.dirname(os.path.abspath(a.register))
    for fid, link, _kind, status in rows:
        if fid in seen:
            fail.append("%s is in the register twice" % fid)
        seen.add(fid)
        if not os.path.exists(os.path.join(base, link)):
            fail.append("%s: the file %s does not exist" % (fid, link))
        if unresolved(status):
            w = os.path.join(a.witnesses, fid)
            if not (os.path.isdir(w) and os.listdir(w)):
                fail.append("%s is unresolved (%s) and has no witness directory %s" % (fid, status[:40], w))
    if a.report:
        ids, bad = limitation_ids(a.report)
        if not ids:
            fail.append("%s has no limitation table (a heading with \"Limitations and defects\" and rows starting with F-NNN)" % a.report)
        for b in bad:
            fail.append("limitation row without a finding id: %s" % b)
        for fid in ids:
            if fid not in seen:
                fail.append("%s is in the limitation table but not in the register" % fid)
        if len(set(ids)) != len(ids):
            fail.append("a finding is in the limitation table twice")
        for fid, _l, _k, status in rows:
            if unresolved(status) and fid not in ids:
                fail.append("%s is unresolved (%s) and not in the limitation table" % (fid, status[:40]))
    for f in fail:
        print("check_findings: " + f)
    if fail:
        return 1
    print("check_findings: ok (%d findings, %d unresolved)" % (len(rows), sum(unresolved(r[3]) for r in rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
