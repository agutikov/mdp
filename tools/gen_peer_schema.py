#!/usr/bin/env python3
"""Generates the description of the mdp_peer summary from src/peer/summary.h.

  tools/gen_peer_schema.py           rewrite docs/peer-summary-schema.json and docs/peer-summary.md
  tools/gen_peer_schema.py --check   fail if either file differs from the header

The JSON file is a JSON Schema (draft 2020-12) of the document written by
`mdp_peer --json` and carries the column order of `--summary-csv` under
"x-csv-columns". The markdown file is the same list as a table. Neither is
edited by hand.
"""
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HEADER = os.path.join(ROOT, "src", "peer", "summary.h")
OUT_JSON = os.path.join(ROOT, "docs", "peer-summary-schema.json")
OUT_MD = os.path.join(ROOT, "docs", "peer-summary.md")

TYPES = {"u": "integer", "d": "number", "s": "string", "b": "boolean"}
TYPE_NAMES = {"u": "integer", "d": "number", "s": "string", "b": "boolean"}


def macro_body(text, name):
    m = re.search(r"#define %s\(([^)]*)\)((?:[^\n]*\\\n)*[^\n]*)" % name, text)
    if not m:
        raise SystemExit("gen_peer_schema: macro %s not found in %s" % (name, HEADER))
    return m.group(2)


def fields(text):
    hist = macro_body(text, "MDP_PEER_HISTOGRAM")
    hist_rows = re.findall(r'X\(p##_(\w+),\s*(\w),\s*what\s*"((?:[^"\\]|\\.)*)"\)', hist)
    body = macro_body(text, "MDP_PEER_SUMMARY_FIELDS")
    out = []
    for line in body.split("\\\n"):
        line = line.strip()
        m = re.match(r'X\((\w+),\s*(\w),\s*"((?:[^"\\]|\\.)*)"\)', line)
        if m:
            out.append((m.group(1), m.group(2), m.group(3)))
            continue
        m = re.match(r'MDP_PEER_HISTOGRAM\(X,\s*(\w+),\s*"((?:[^"\\]|\\.)*)"\)', line)
        if m:
            for suffix, t, tail in hist_rows:
                out.append((m.group(1) + "_" + suffix, t, m.group(2) + tail))
            continue
        if line:
            raise SystemExit("gen_peer_schema: cannot read line: %r" % line)
    if not out:
        raise SystemExit("gen_peer_schema: no fields found")
    return out


def build():
    text = open(HEADER).read()
    version = int(re.search(r"#define MDP_PEER_SUMMARY_SCHEMA_VERSION\s+(\d+)", text).group(1))
    fs = fields(text)
    props = {}
    for name, t, desc in fs:
        p = {"type": TYPES[t], "description": desc}
        if t == "u":
            p["minimum"] = 0
        props[name] = p
    props["schema"]["const"] = version
    props["sources"] = {
        "type": "array",
        "description": "One entry per stream received: the data (and request) messages of a source, and its responses",
        "items": {
            "type": "object",
            "additionalProperties": False,
            "required": ["src", "stream", "received", "bytes", "duplicates", "missing", "announced", "ended", "digest"],
            "properties": {
                "src": {"type": "integer", "minimum": 0, "description": "Source number (its --id)"},
                "stream": {"type": "string", "description": "data or response"},
                "received": {"type": "integer", "minimum": 0, "description": "Distinct good messages"},
                "bytes": {"type": "integer", "minimum": 0, "description": "Their payload bytes"},
                "duplicates": {"type": "integer", "minimum": 0, "description": "Good messages received more than once"},
                "missing": {"type": "integer", "minimum": 0, "description": "Sequence numbers missing"},
                "announced": {"type": "integer", "minimum": 0, "description": "Messages the source announced at its end (0 if it did not)"},
                "ended": {"type": "boolean", "description": "The source announced its end of stream"},
                "digest": {"type": "string", "description": "Digest of the good messages of this stream, hexadecimal"},
            },
        },
    }
    props["stats"] = {
        "type": "object",
        "description": "The library statistics at the end of the run, the document of mdp::stats_to_json() (stats-schema.json)",
    }
    names = [n for n, _, _ in fs]
    schema = {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "mdp_peer summary (--json)",
        "x-generated-by": "tools/gen_peer_schema.py from src/peer/summary.h; do not edit",
        "x-schema-version": version,
        "x-csv-columns": names,
        "x-csv-notes": "--summary-csv writes this header and one row with the flat fields; sources and stats are only in the JSON document.",
        "type": "object",
        "additionalProperties": False,
        "required": names + ["sources", "stats"],
        "properties": props,
    }
    md = [
        "# mdp_peer summary fields",
        "",
        "Generated from `src/peer/summary.h` by `tools/gen_peer_schema.py`; do not edit.",
        "",
        "Schema version %d. `mdp_peer --json PATH` writes one JSON object with these fields, a" % version,
        "`sources` array (one entry per stream received) and `stats` (the library statistics, see",
        "[statistics.md](statistics.md)); `--summary-csv PATH` writes a header and one row of the flat fields in",
        "this order. The machine-readable form is [peer-summary-schema.json](peer-summary-schema.json).",
        "",
        "| Field | Type | Meaning |",
        "| --- | --- | --- |",
    ]
    for name, t, desc in fs:
        md.append("| `%s` | %s | %s |" % (name, TYPE_NAMES[t], desc))
    md.append("")
    return json.dumps(schema, indent=2) + "\n", "\n".join(md)


def main():
    j, m = build()
    if "--check" in sys.argv[1:]:
        for path, content in ((OUT_JSON, j), (OUT_MD, m)):
            current = open(path).read() if os.path.exists(path) else ""
            if current != content:
                sys.stderr.write("gen_peer_schema: %s is out of date; run tools/gen_peer_schema.py\n" % path)
                sys.exit(1)
        return
    open(OUT_JSON, "w").write(j)
    open(OUT_MD, "w").write(m)


if __name__ == "__main__":
    main()
