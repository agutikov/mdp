#!/usr/bin/env python3
"""Generates docs/stats-schema.json from the field lists in include/mdp/stats.h.

  tools/gen_stats_schema.py           rewrite docs/stats-schema.json
  tools/gen_stats_schema.py --check   fail if the file differs from the header

The file describes the JSON document of mdp::stats_to_json() (JSON Schema,
draft 2020-12) and carries the CSV column order of mdp::stats_csv_writer under
"x-csv-columns". It is never edited by hand.
"""
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HEADER = os.path.join(ROOT, "include", "mdp", "stats.h")
OUT = os.path.join(ROOT, "docs", "stats-schema.json")


def fields(text, macro):
    m = re.search(r"#define %s\(X\)((?:[^\n]*\\\n)*[^\n]*)" % macro, text)
    if not m:
        raise SystemExit("gen_stats_schema: macro %s not found in %s" % (macro, HEADER))
    out = re.findall(r'X\((\w+),\s*"((?:[^"\\]|\\.)*)"\)', m.group(1))
    if not out:
        raise SystemExit("gen_stats_schema: no fields in %s" % macro)
    return out


def uint(desc):
    return {"type": "integer", "minimum": 0, "description": desc}


def obj(props, required=None):
    return {"type": "object", "additionalProperties": False,
            "required": required if required is not None else list(props), "properties": props}


def build():
    text = open(HEADER).read()
    version = int(re.search(r"#define MDP_STATS_SCHEMA_VERSION\s+(\d+)", text).group(1))
    counters = fields(text, "MDP_COUNTERS")
    io = fields(text, "MDP_IO_COUNTERS")
    sock = fields(text, "MDP_SOCKET_SIZES")
    gauges = fields(text, "MDP_GAUGES")
    peer_gauges = fields(text, "MDP_PEER_GAUGES")
    kinds = fields(text, "MDP_LATENCY_KINDS")
    latency_fields = fields(text, "MDP_LATENCY_FIELDS")
    trace = fields(text, "MDP_TRACE_FIELDS")
    memory = fields(text, "MDP_MEMORY_FIELDS")
    copies = fields(text, "MDP_COPY_FIELDS")
    rec_times = fields(text, "MDP_RECOVERY_TIMES")
    rec_counts = fields(text, "MDP_RECOVERY_COUNTS")
    count_fields = fields(text, "MDP_COUNT_FIELDS")
    rec_scalars = fields(text, "MDP_RECOVERY_SCALARS")

    peer_props = {
        "id": uint("Peer number, in order of creation"),
        "address": {"type": "string", "description": "Peer address, ip:port"},
        "counters": {"$ref": "#/$defs/counters"},
        "gauges": {"$ref": "#/$defs/gauges"},
    }
    for n, d in peer_gauges:
        peer_props[n] = uint(d)
    peer_props["latency"] = {"$ref": "#/$defs/latency"}
    peer_props["recovery"] = {"$ref": "#/$defs/recovery"}

    columns = (["schema", "t_ms", "scope", "peer", "address"] + [n for n, _ in counters] + [n for n, _ in gauges]
               + [n for n, _ in peer_gauges] + [n for n, _ in io] + [n for n, _ in sock])

    return {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "MDP statistics snapshot (mdp::stats_to_json)",
        "x-generated-by": "tools/gen_stats_schema.py from include/mdp/stats.h; do not edit",
        "x-schema-version": version,
        "x-csv-columns": columns,
        "x-csv-notes": "One row with scope 'instance' (peer and address empty, peer gauges empty) and one row "
                       "per peer with scope 'peer' (io counters and socket sizes empty) per write; t_ms is the time since the writer "
                       "was created.",
        **obj({
            "schema": {"const": version, "description": "Schema version"},
            "peer_count": uint("Number of peers"),
            "counters": {"$ref": "#/$defs/counters"},
            "io": {"$ref": "#/$defs/io"},
            "socket": {"$ref": "#/$defs/socket"},
            "gauges": {"$ref": "#/$defs/gauges"},
            "latency_histograms": {"type": "boolean", "description": "The latency histograms are on (config latency_histograms); when false every latency summary is zero: not measured"},
            "latency": {"$ref": "#/$defs/latency"},
            "recovery_histograms": {"type": "boolean", "description": "The recovery distributions are on (config recovery_histograms); when false every recovery summary is zero: not measured"},
            "recovery": {"$ref": "#/$defs/recovery"},
            "trace": {"$ref": "#/$defs/trace"},
            "memory": {"$ref": "#/$defs/memory"},
            "copies": {"$ref": "#/$defs/copies"},
            "peers": {"type": "array", "items": {"$ref": "#/$defs/peer"}},
        }),
        "$defs": {
            "counters": obj({n: uint(d) for n, d in counters}),
            "io": obj({n: uint(d) for n, d in io}),
            "socket": obj({n: uint(d) for n, d in sock}),
            "gauges": obj({n: uint(d) for n, d in gauges}),
            "latency_summary": obj({n: uint(d) for n, d in latency_fields}),
            "latency": obj({n: {"$ref": "#/$defs/latency_summary", "description": d} for n, d in kinds}),
            "count_summary": obj({n: uint(d) for n, d in count_fields}),
            "recovery": obj({**{n: {"$ref": "#/$defs/latency_summary", "description": d} for n, d in rec_times},
                             **{n: {"$ref": "#/$defs/count_summary", "description": d} for n, d in rec_counts},
                             **{n: uint(d) for n, d in rec_scalars}}),
            "trace": obj({n: uint(d) for n, d in trace}),
            "memory": obj({n: uint(d) for n, d in memory}),
            "copies": obj({n: uint(d) for n, d in copies}),
            "peer": obj(peer_props),
        },
    }


def main():
    text = json.dumps(build(), indent=2) + "\n"
    if "--check" in sys.argv[1:]:
        have = open(OUT).read() if os.path.exists(OUT) else None
        if have != text:
            print("gen_stats_schema: docs/stats-schema.json is out of date; run tools/gen_stats_schema.py", file=sys.stderr)
            return 1
        print("gen_stats_schema: ok")
        return 0
    with open(OUT, "w") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
