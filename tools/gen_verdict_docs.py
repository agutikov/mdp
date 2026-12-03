#!/usr/bin/env python3
"""Generates the description of the run verdicts of mdp_peer from src/peer/verdicts.h.

  tools/gen_verdict_docs.py           rewrite docs/verdict-schema.json and docs/metrics/verdict-fields.md
  tools/gen_verdict_docs.py --check   fail if either differs from the header, or if docs/metrics/13-verdicts.md does
                                      not define exactly the verdicts of the header, in the same order

The JSON file is a JSON Schema (draft 2020-12) of the document `mdp_peer --verdicts` writes and `mdp_peer --evaluate`
prints; its version is `x-schema-version`. The markdown file lists the verdicts, the evidence they are a function of and
the samples of the series. Neither is edited by hand; the definitions of the verdicts are the page
docs/metrics/13-verdicts.md.
"""
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HEADER = os.path.join(ROOT, "src", "peer", "verdicts.h")
OUT_JSON = os.path.join(ROOT, "docs", "verdict-schema.json")
OUT_MD = os.path.join(ROOT, "docs", "metrics", "verdict-fields.md")
PAGE = os.path.join(ROOT, "docs", "metrics", "13-verdicts.md")

TYPES = {"u": "integer", "d": "number", "s": "string", "b": "boolean"}
STATUSES = ["pass", "fail", "unavailable", "not_applicable"]


def macro_body(text, name):
    m = re.search(r"#define %s\(X\)((?:[^\n]*\\\n)*[^\n]*)" % name, text)
    if not m:
        raise SystemExit("gen_verdict_docs: macro %s not found in %s" % (name, HEADER))
    return m.group(1)


def rows(text, name, with_type):
    pattern = r'X\((\w+),\s*(\w),\s*"((?:[^"\\]|\\.)*)"\)' if with_type else r'X\((\w+),\s*"((?:[^"\\]|\\.)*)"\)'
    out = []
    for line in macro_body(text, name).split("\\\n"):
        line = line.strip()
        if not line:
            continue
        m = re.match(pattern, line)
        if not m:
            raise SystemExit("gen_verdict_docs: cannot read line of %s: %r" % (name, line))
        out.append(m.groups())
    if not out:
        raise SystemExit("gen_verdict_docs: no rows in %s" % name)
    return out


def read_header():
    text = open(HEADER).read()
    version = int(re.search(r"#define MDP_VERDICT_SCHEMA_VERSION\s+(\d+)", text).group(1))
    return version, rows(text, "MDP_VERDICTS", False), rows(text, "MDP_EVIDENCE_FIELDS", True), rows(text, "MDP_SAMPLE_FIELDS", True)


def fields(text=None):
    """(name, type, description) of the evidence and of the sample fields, for the catalogue's name check."""
    _, _, ev, sm = read_header()
    return list(ev) + list(sm)


def prop(t, desc):
    p = {"type": TYPES[t], "description": desc}
    if t == "u":
        p["minimum"] = 0
    return p


def build():
    version, verdicts, evidence, samples = read_header()
    sample_schema = {
        "type": "object",
        "additionalProperties": False,
        "required": [n for n, _, _ in samples],
        "properties": {n: prop(t, d) for n, t, d in samples},
    }
    ev_props = {n: prop(t, d) for n, t, d in evidence}
    ev_props["series"] = {"type": "array", "description": "The samples, oldest first", "items": sample_schema}
    verdict_schema = {
        "type": "object",
        "additionalProperties": False,
        "required": ["status", "detail"],
        "properties": {
            "status": {"type": "string", "enum": STATUSES, "description": "pass, fail, unavailable (could not be judged: nothing is claimed) or not_applicable (the peer has no such role)"},
            "detail": {"type": "string", "description": "The figures behind the status; for a fail, the reasons"},
        },
    }
    props = {
        "verdict_schema": {"type": "integer", "const": version, "description": "Version of this document layout"},
        "eligible": {"type": "boolean", "description": "No verdict failed and every verdict a goodput claim rests on is pass or not_applicable"},
        "failed": {"type": "array", "items": {"type": "string"}, "description": "Names of the verdicts that failed"},
        "unavailable": {"type": "array", "items": {"type": "string"}, "description": "Names of the verdicts that could not be judged"},
        "verdicts": {
            "type": "object",
            "additionalProperties": False,
            "required": [n for n, _ in verdicts],
            "properties": {n: dict(verdict_schema, description=d) for n, d in verdicts},
        },
        "evidence": {
            "type": "object",
            "additionalProperties": False,
            "required": [n for n, _, _ in evidence] + ["series"],
            "properties": ev_props,
        },
    }
    schema = {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "mdp_peer verdicts (--verdicts, --evaluate)",
        "x-generated-by": "tools/gen_verdict_docs.py from src/peer/verdicts.h; do not edit",
        "x-schema-version": version,
        "x-verdicts": [n for n, _ in verdicts],
        "type": "object",
        "additionalProperties": False,
        "required": list(props),
        "properties": props,
    }
    md = [
        "# Verdict fields",
        "",
        "Generated from `src/peer/verdicts.h` by `tools/gen_verdict_docs.py`; do not edit.",
        "",
        "Schema version %d. `mdp_peer --verdicts PATH` writes one JSON object: `verdict_schema`, `eligible`," % version,
        "`failed`, `unavailable`, `verdicts` (one object with a `status` and a `detail` per verdict) and `evidence`, the",
        "numbers the verdicts are a function of, with the `series` of samples. `mdp_peer --evaluate PATH` reads the",
        "evidence of such a document and prints the verdicts again; `tools/verify_run.py` does that after a run and",
        "demands the same answer. The machine-readable form is [verdict-schema.json](../verdict-schema.json); the",
        "definitions are on [13-verdicts.md](13-verdicts.md).",
        "",
        "A status is one of `pass`, `fail`, `unavailable` (could not be judged: nothing is claimed) or `not_applicable`",
        "(the peer has no such role).",
        "",
        "## Verdicts",
        "",
        "| Verdict | Meaning |",
        "| --- | --- |",
    ]
    for n, d in verdicts:
        md.append("| `%s` | %s |" % (n, d))
    md += ["", "## Evidence", "", "| Field | Type | Meaning |", "| --- | --- | --- |"]
    for n, t, d in evidence:
        md.append("| `%s` | %s | %s |" % (n, TYPES[t], d))
    md += ["", "## Samples of the series", "", "| Field | Type | Meaning |", "| --- | --- | --- |"]
    for n, t, d in samples:
        md.append("| `%s` | %s | %s |" % (n, TYPES[t], d))
    md.append("")
    return json.dumps(schema, indent=2) + "\n", "\n".join(md), [n for n, _ in verdicts]


def page_errors(names):
    if not os.path.exists(PAGE):
        return ["%s does not exist" % PAGE]
    ids = re.findall(r"^### `(\w+)`", open(PAGE).read(), re.M)
    if ids != names:
        return ["%s defines %s, the header has %s" % (PAGE, ids, names)]
    return []


def main():
    j, m, names = build()
    errors = page_errors(names)
    if "--check" in sys.argv[1:]:
        for path, content in ((OUT_JSON, j), (OUT_MD, m)):
            current = open(path).read() if os.path.exists(path) else ""
            if current != content:
                errors.append("%s is out of date; run tools/gen_verdict_docs.py" % path)
        for e in errors:
            sys.stderr.write("gen_verdict_docs: %s\n" % e)
        sys.exit(1 if errors else 0)
    open(OUT_JSON, "w").write(j)
    open(OUT_MD, "w").write(m)
    for e in errors:
        sys.stderr.write("gen_verdict_docs: %s\n" % e)
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
