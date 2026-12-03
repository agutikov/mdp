#!/usr/bin/env python3
"""Generates the description of the mdp_peer summary from src/peer/summary.h.

  tools/gen_peer_schema.py           rewrite docs/peer-summary-schema.json and docs/peer-summary.md
  tools/gen_peer_schema.py --check   fail if either file differs from the header

The JSON file is a JSON Schema (draft 2020-12) of the document written by
`mdp_peer --json` and carries the column order of `--summary-csv` under
"x-csv-columns". Every flat field carries its unit ("x-unit"), the metrics that
define it ("x-definition", links into docs/metrics/) and, for a time that is a
difference of the clocks of two processes, "x-one-host-only". The markdown file is the
same list as a table. Neither is edited by hand.
"""
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import metric_pages  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HEADER = os.path.join(ROOT, "src", "peer", "summary.h")
OUT_JSON = os.path.join(ROOT, "docs", "peer-summary-schema.json")
OUT_MD = os.path.join(ROOT, "docs", "peer-summary.md")

TYPES = {"u": "integer", "d": "number", "s": "string", "b": "boolean"}
TYPE_NAMES = {"u": "integer", "d": "number", "s": "string", "b": "boolean"}
# What one unit of a value is. A field whose unit is not here fails the generator, so a new field says what it counts.
UNITS = {
    "version", "text", "flag", "number", "status", "ratio", "samples", "messages", "requests", "responses", "markers", "sources", "calls",
    "bytes", "seconds", "milliseconds", "microseconds", "nanoseconds per message", "nanoseconds per byte",
    "messages per second", "gigabytes per second", "gigabits per second", "datagrams per second",
}
SCOPES = {"": "", "one_host": "valid on one host only: a difference of the readings of the clocks of two processes"}


def macro_body(text, name):
    m = re.search(r"#define %s\(([^)]*)\)((?:[^\n]*\\\n)*[^\n]*)" % name, text)
    if not m:
        raise SystemExit("gen_peer_schema: macro %s not found in %s" % (name, HEADER))
    return m.group(2)


def fields(text):
    hist = macro_body(text, "MDP_PEER_HISTOGRAM")
    hist_rows = re.findall(r'X\(p##_(\w+),\s*(\w),\s*"([^"]*)",\s*scope,\s*what\s*"((?:[^"\\]|\\.)*)"\)', hist)
    body = macro_body(text, "MDP_PEER_SUMMARY_FIELDS")
    out = []
    for line in body.split("\\\n"):
        line = line.strip()
        m = re.match(r'X\((\w+),\s*(\w),\s*"([^"]*)",\s*"([^"]*)",\s*"((?:[^"\\]|\\.)*)"\)', line)
        if m:
            out.append(m.groups())
            continue
        m = re.match(r'MDP_PEER_HISTOGRAM\(X,\s*(\w+),\s*"((?:[^"\\]|\\.)*)",\s*"([^"]*)"\)', line)
        if m:
            for suffix, t, unit, tail in hist_rows:
                out.append((m.group(1) + "_" + suffix, t, unit, m.group(3), m.group(2) + tail))
            continue
        if line:
            raise SystemExit("gen_peer_schema: cannot read line: %r" % line)
    if not out:
        raise SystemExit("gen_peer_schema: no fields found")
    for name, _, unit, scope, _ in out:
        if unit not in UNITS:
            raise SystemExit("gen_peer_schema: field %s: unit %r is not in UNITS" % (name, unit))
        if scope not in SCOPES:
            raise SystemExit("gen_peer_schema: field %s: scope %r is not one of %s" % (name, scope, sorted(SCOPES)))
    return out


def build():
    text = open(HEADER).read()
    version = int(re.search(r"#define MDP_PEER_SUMMARY_SCHEMA_VERSION\s+(\d+)", text).group(1))
    fs = fields(text)
    defs = metric_pages.definitions()
    props = {}
    for name, t, unit, scope, desc in fs:
        p = {"type": TYPES[t], "description": desc, "x-unit": unit}
        links = metric_pages.paths(defs, name, "metrics/")
        if links:
            p["x-definition"] = links
        if scope:
            p["x-one-host-only"] = True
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
    names = [f[0] for f in fs]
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
        "Each field has a unit and, where a metric of the catalogue is made from it, the metrics that define it",
        "(links into [metrics/](metrics/README.md)). A field marked *one host only* is a difference of the readings of",
        "the clocks of two processes: it means something only when both ran on one host.",
        "",
        "| Field | Type | Unit | Definition | Meaning |",
        "| --- | --- | --- | --- | --- |",
    ]
    for name, t, unit, scope, desc in fs:
        note = " (*one host only*)" if scope else ""
        md.append("| `%s` | %s | %s%s | %s | %s |" % (name, TYPE_NAMES[t], unit, note, metric_pages.links(defs, name, "metrics/"), desc))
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
