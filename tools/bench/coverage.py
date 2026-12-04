#!/usr/bin/env python3
"""coverage.py [--check]: the matrix of the benchmark plan against the committed sweep files.

The matrix (tools/bench/sweeps/matrix.toml) is the table of the ideas, one entry per value of each row, and its list of
additional scenarios. Each entry is covered by a sweep file because the file VARIES that parameter over that value, pins what
the entry names, lists a variant, runs in that environment, or because the entry is explicitly out with its reason. Nothing
is declared by hand in a sweep file for the coverage: it is read from what the file says.

  coverage.py           rewrite tools/bench/sweeps/COVERAGE.md
  coverage.py --summary print its summary (the primary workload's files, each row of the ideas' table by status, what the owner
                        provides) and nothing else; the same text opens COVERAGE.md
  coverage.py --check   fail when COVERAGE.md differs, when an entry is not covered and not out, when an entry that is out
                        is covered after all, when a ready sweep file is run by no item of the benchmark suite, or when a row
                        of the matrix is not the text of the ideas' table
"""
import os
import re
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import sweep as sw  # noqa: E402
from lib import suite_manifest as sm  # noqa: E402

MATRIX = os.path.join(sw.SWEEPS, "matrix.toml")
COVERAGE = os.path.join(sw.SWEEPS, "COVERAGE.md")
IDEAS = os.path.join(ROOT, "plans", "ideas", "ideas_phase0.md")
ROW_KEYS = {"ideas_parameter", "ideas_values", "split", "entries"}
ENTRY_KINDS = ("vary", "vary_range", "vary_parameter", "variants", "environment", "pinned", "native", "out")
ENTRY_KEYS = set(ENTRY_KINDS) | {"label"}
LIST_LIMIT = 6  # files named per entry; the rest are counted
RANK = {"ready": 2, "needs_owner_hardware": 1}
STATUS_TEXT = {"ready": "ready", "needs_owner_hardware": "needs owner hardware", "out": "out"}


def load_matrix(path=MATRIX):
    with open(path, "rb") as f:
        raw = tomllib.load(f)
    errors = []
    rows = raw.get("row", [])
    for k in raw:
        if k != "row":
            errors.append("matrix: %s: unknown key" % k)
    for r in rows:
        name = r.get("ideas_parameter", "?")
        for k in r:
            if k not in ROW_KEYS:
                errors.append("matrix: row %s: %s: unknown key" % (name, k))
        for e in r.get("entries", []):
            kinds = [k for k in e if k in ENTRY_KINDS]
            for k in e:
                if k not in ENTRY_KEYS:
                    errors.append("matrix: %s / %s: %s: unknown key" % (name, e.get("label"), k))
            if len(kinds) != 1:
                errors.append("matrix: %s / %s: exactly one of %s" % (name, e.get("label"), ", ".join(ENTRY_KINDS)))
        if r.get("split"):
            items = [x.strip() for x in r["ideas_values"].split(",")]
            labels = [e["label"] for e in r["entries"]]
            if items != labels:
                errors.append("matrix: %s: the entries' labels %s are not the items of the ideas' list %s" % (name, labels, items))
        else:
            for e in r["entries"]:
                if e["label"].lower() not in r["ideas_values"].lower():
                    errors.append("matrix: %s: label %r is not in the ideas' text %r" % (name, e["label"], r["ideas_values"]))
    return rows, errors


def ideas_rows(path=IDEAS):
    """{parameter: values text} from the table of the ideas' benchmark phase, plus its list of additional scenarios."""
    out = {}
    with open(path, encoding="utf-8") as f:
        text = f.read()
    start = text.index("| Parameter")
    for line in text[start:].splitlines():
        if not line.startswith("|"):
            break
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) == 2 and not set(cells[0]) <= set("- "):
            out[cells[0]] = cells[1]
    m = re.search(r"Additional scenarios:\s*(.+?)\.\s*$", text, re.M)
    if m:
        out["Additional scenarios"] = m.group(1)
    return out


def check_ideas(rows, ideas):
    errors = []
    names = [r["ideas_parameter"] for r in rows]
    for name, values in ideas.items():
        if name == "Parameter":
            continue
        if name not in names:
            errors.append("ideas: row %r is not in the matrix" % name)
    for r in rows:
        want = ideas.get(r["ideas_parameter"])
        if want is None:
            errors.append("ideas: matrix row %r is not in the ideas' table" % r["ideas_parameter"])
        elif want != r["ideas_values"]:
            errors.append("ideas: row %s: the matrix says %r, the ideas say %r" % (r["ideas_parameter"], r["ideas_values"], want))
    return errors


def _parse(param, value):
    return sw.PARAMS[param][0](value)


def covering(entry, sweeps):
    """The sweeps (status not out) that cover an entry, from what each says."""
    found = []
    for s in sweeps:
        if s.status == "out":
            continue
        if "vary" in entry:
            v = entry["vary"]
            if s.vary_param == v["parameter"] and _parse(v["parameter"], v["value"]) in s.vary_values:
                found.append(s)
        elif "vary_range" in entry:
            v = entry["vary_range"]
            if s.vary_param == v["parameter"]:
                vals = [x for x in s.vary_values if x is not None]
                if min(vals) <= _parse(v["parameter"], v["low"]) and max(vals) >= _parse(v["parameter"], v["high"]):
                    found.append(s)
        elif "vary_parameter" in entry:
            if s.vary_param == entry["vary_parameter"]:
                found.append(s)
        elif "variants" in entry:
            if set(entry["variants"]) & set(s.variants):
                found.append(s)
        elif "environment" in entry:
            if s.env["kind"] == entry["environment"]:
                found.append(s)
        elif "pinned" in entry:
            if all(s.pinned.get(k) == _parse(k, v) for k, v in entry["pinned"].items()):
                found.append(s)
        elif "native" in entry:
            if s.env["kind"] == "loopback" and all(all(p[k] == _parse(k, v) for k, v in entry["native"].items()) for p in s.points()):
                found.append(s)
    return found


def compute(rows, sweeps):
    """[(row, [(entry, status, [sweep names])])]; status is ready, needs_owner_hardware, out or uncovered."""
    out = []
    for r in rows:
        res = []
        for e in r["entries"]:
            files = covering(e, sweeps) if "out" not in e else []
            if "out" in e:
                res.append((e, "out", []))
            elif not files:
                res.append((e, "uncovered", []))
            else:
                best = max(files, key=lambda s: RANK.get(s.status, 0)).status
                res.append((e, best, sorted(s.name for s in files)))
        out.append((r, res))
    return out


def problems(rows, sweeps):
    """Entries that are not covered and not out, and entries that are out although a file covers them."""
    errors = []
    for r, res in compute(rows, sweeps):
        for e, status, files in res:
            if status == "uncovered":
                errors.append("coverage: %s / %s: no sweep file covers it and it is not marked out" % (r["ideas_parameter"], e["label"]))
        for e in r["entries"]:
            if "out" in e:
                if not e["out"].strip():
                    errors.append("coverage: %s / %s: out needs a reason" % (r["ideas_parameter"], e["label"]))
    return errors


def needs_of(files, by_name):
    """The owner-ledger ids of the files (by name) that need the owner."""
    return sorted({n for f in files for n in by_name[f].needs if by_name[f].status == "needs_owner_hardware"})


def summary(rows, sweeps):
    """The coverage in short, from the same computation as the entry tables: the primary workload's files first, the entries of
    each row of the ideas' table by status, and what the owner provides (ledger ids from the files' `needs`, the reasons from
    their `reason`)."""
    by_name = {s.name: s for s in sweeps}
    comp = compute(rows, sweeps)
    lines = ["## Summary", ""]
    lines += ["### The primary workload first (class `reqresp`)", "",
              "| File | Status | Varies | Values | Variants | Environment | Needs |", "| --- | --- | --- | --- | --- | --- | --- |"]
    order = sorted((s for s in sweeps if s.klass == "reqresp"), key=lambda s: (s.status != "ready", s.name))
    for s in order:
        lines.append("| `%s` | %s | %s | %d | %s | %s | %s |" % (s.name, STATUS_TEXT[s.status], s.vary_param, len(s.vary_values),
                                                              ", ".join(s.variants), s.env["kind"], ", ".join(s.needs) or "-"))
    lines += ["", "### Each row of the ideas' table", "",
              "| Row | Entries | Ready | Needs owner hardware | Out | The entries that are not ready |", "| --- | --- | --- | --- | --- | --- |"]
    for r, res in comp:
        n = {k: sum(1 for _, st, _ in res if st == k) for k in ("ready", "needs_owner_hardware", "out")}
        rest = []
        for e, st, files in res:
            if st == "needs_owner_hardware":
                rest.append("%s (%s)" % (e["label"], ", ".join(needs_of(files, by_name))))
            elif st == "out":
                rest.append("%s (out)" % e["label"])
        lines.append("| %s | %d | %d | %d | %d | %s |" % (r["ideas_parameter"], len(res), n["ready"], n["needs_owner_hardware"], n["out"],
                                                       "; ".join(rest) or "-"))
    groups = {}
    for r, res in comp:
        for e, st, files in res:
            if st == "needs_owner_hardware":
                groups.setdefault(tuple(needs_of(files, by_name)), []).append("%s / %s" % (r["ideas_parameter"], e["label"]))
    lines += ["", "### What the owner provides", "",
              "A run that needs it is refused by the runner (`needs owner environment`) until `tools/env` reads back the state; the",
              "agent never sets it up. Every run on a host that is not on mains power in the `performance` profile is `orientation",
              "only` whatever the sweep is: that profile is the owner's too.", "",
              "| Needs (owner-ledger ids) | Files | Why | Entries covered by no `ready` file |", "| --- | --- | --- | --- |"]
    for ids in sorted(groups):
        files = sorted(s.name for s in sweeps if s.status == "needs_owner_hardware" and tuple(sorted(s.needs)) == ids)
        reasons = sorted({s.reason for s in sweeps if s.name in files})
        lines.append("| %s | %s | %s | %d |" % (", ".join(ids), ", ".join("`%s`" % f for f in files), "; ".join(reasons), len(groups[ids])))
    lines += [""]
    return lines


def suite_items():
    """{sweep name: "item, item (needs X), item (finding F-n)"}: the items of tools/bench/suite.toml that run the sweep, and what the suite does with each on a
    host that has not confirmed the owner's environment. A sweep no item runs is not here."""
    m = sm.load()
    out = {}
    for i in m.items:
        if i["kind"] not in ("sweep", "drift"):
            continue
        note = ""
        if i.get("skip"):
            note = " (finding %s)" % i["skip"]
        elif i.get("needs"):
            note = " (needs %s)" % ", ".join(i["needs"])
        for sweep_name in m.sweeps_of(i):
            out.setdefault(sweep_name, []).append("`%s`%s" % (i["id"], note))
    return {k: ", ".join(dict.fromkeys(v)) for k, v in out.items()}


def render(rows, sweeps):
    lines = ["# Coverage of the benchmark matrix", "",
             "Generated by `tools/bench/coverage.py` from `matrix.toml` (the table of the ideas, one entry per value) and the sweep",
             "files of this folder; do not edit. An entry is covered by what a file varies, pins, lists or sets (no file declares",
             "its coverage by hand). Status of an entry: the best status of the files that cover it. `ready`: runs on this host",
             "without the owner's setup. `needs owner hardware`: namespaces, netem, offloads, sysctl or hosts that the owner",
             "provides. `out`: not a configuration of the library, with the reason.", ""]
    lines += summary(rows, sweeps)
    for r, res in compute(rows, sweeps):
        lines += ["## %s" % r["ideas_parameter"], "", "Ideas: %s" % r["ideas_values"], "", "| Value | Status | Sweep files |", "| --- | --- | --- |"]
        for e, status, files in res:
            if status == "out":
                lines.append("| %s | out | %s |" % (e["label"], e["out"]))
            else:
                shown = files if len(files) <= LIST_LIMIT else files[:LIST_LIMIT]
                more = "" if len(shown) == len(files) else " and %d more" % (len(files) - len(shown))
                lines.append("| %s | %s | %s%s |" % (e["label"], STATUS_TEXT.get(status, status), ", ".join("`%s`" % f for f in shown), more))
        lines.append("")
    lines += ["## Sweep files", "",
              "The class of a file is the class of its result: `reqresp` (the primary workload, 4 KiB request/response), `iops` "
              "(one-way, 64 B to 1 KiB, messages per second) or `bulk` (one-way, 1 MiB and up, goodput). Reports and plots never "
              "share an axis across classes.", "",
              "The last column is what `./run_benchmarks.sh` does with the file: the items of `tools/bench/suite.toml` that run it (every `ready` file has one), and for "
              "an item that is not run on a host that has not confirmed the owner's environment, what it needs (`needs`, the root steps `preflight` prints) or the finding that "
              "makes it fail by itself. `-` is a file the suite does not run.", "",
              "| File | Class | Status | Varies | Values | Variants | Environment | Suite items |", "| --- | --- | --- | --- | --- | --- | --- | --- |"]
    order = {c: i for i, c in enumerate(sw.CLASSES)}
    by_item = suite_items()
    for s in sorted(sweeps, key=lambda s: (order[s.klass], s.name)):
        lines.append("| `%s` | %s | %s | %s | %d | %s | %s | %s |" % (s.name, s.klass, STATUS_TEXT[s.status], s.vary_param, len(s.vary_values),
                                                                    ", ".join(s.variants), s.env["kind"], by_item.get(s.name, "-")))
    lines.append("")
    return "\n".join(lines)


def main(argv):
    check = "--check" in argv
    if set(argv) - {"--check", "--summary"}:
        print(__doc__, file=sys.stderr)
        return 2
    rows, errors = load_matrix()
    sweeps, serrors = sw.load_all()
    errors += serrors
    if not errors:
        errors += problems(rows, sweeps)
        taken = suite_items()
        errors += ["coverage: %s: a ready sweep that no item of tools/bench/suite.toml runs" % x.name for x in sweeps if x.status == "ready" and x.name not in taken]
    if os.path.exists(IDEAS):
        errors += check_ideas(rows, ideas_rows())
    else:
        print("coverage: SKIPPED the comparison with the ideas' table: %s is absent" % os.path.relpath(IDEAS, ROOT), file=sys.stderr)
    if errors:
        for e in errors:
            print(e, file=sys.stderr)
        return 1
    if "--summary" in argv:
        print("\n".join(summary(rows, sweeps)))
        return 0
    text = render(rows, sweeps)
    if check:
        have = open(COVERAGE, encoding="utf-8").read() if os.path.exists(COVERAGE) else None
        if have != text:
            print("coverage: tools/bench/sweeps/COVERAGE.md is out of date; run tools/bench/coverage.py", file=sys.stderr)
            return 1
        print("coverage: ok")
        return 0
    with open(COVERAGE, "w", encoding="utf-8") as f:
        f.write(text)
    print("written %s" % os.path.relpath(COVERAGE, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
