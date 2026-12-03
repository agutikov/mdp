#!/usr/bin/env python3
"""Generates the schema of the run record, docs/run-schema.json, and its field tables, docs/run-record.md.

  tools/gen_run_schema.py           rewrite both files
  tools/gen_run_schema.py --check   fail if either differs from its sources

A run is a folder with `run.json` (one record: the fingerprint, and for every peer its summary, its collectors' document
and its verdicts, and the verdicts of the run) and `series.csv` (the statistics time series of every peer). The schema is
put together from the sources of its parts, never written twice:

  summary     src/peer/summary.h           (tools/gen_peer_schema.py)
  stats       include/mdp/stats.h          (tools/gen_stats_schema.py), also the columns of series.csv
  verdicts    src/peer/verdicts.h          (tools/gen_verdict_docs.py)
  collectors, fingerprint   the layouts in tools/collect/fields.py, with the unit and meaning of every key
  definitions the `Names` lines of docs/metrics/NN-*.md (tools/metric_pages.py)

Neither file is edited by hand. tools/validate_run.py validates a run against the schema.
"""
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "collect"))
import fields as cf  # noqa: E402  (tools/collect/fields.py)
import metric_pages  # noqa: E402

OUT_JSON = os.path.join(ROOT, "docs", "run-schema.json")
OUT_MD = os.path.join(ROOT, "docs", "run-record.md")

# Changes with any field of the record added, removed or renamed, and whenever the schema of a part changes.
RUN_SCHEMA_VERSION = 2
RUN_FILE = "run.json"
SERIES_FILE = "series.csv"
PEER_COLUMN = "run_peer"
VERDICT_STATUSES = ["pass", "fail", "unavailable", "not_applicable"]


def load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + ".py"))
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


# ---- units of the library's columns -----------------------------------------------------------------------------------

STATS_UNITS = {
    "schema": "version", "t_ms": "milliseconds", "scope": "text", "peer": "number", "address": "text",
    "messages_sent": "datagrams", "messages_received": "datagrams", "retransmissions_data": "datagrams",
    "retransmissions_confirmation": "entries", "confirmations_ignored": "entries", "stale_incarnation": "entries",
    "duplicates_dropped": "messages", "stale_dropped": "messages", "rx_queue_full": "messages", "reassemblies_expired": "messages",
    "reordered_seen": "messages", "window_anomalies": "events",
    "recvmmsg_calls": "calls", "sendmmsg_calls": "calls", "recvmmsg_datagrams": "datagrams", "sendmmsg_datagrams": "datagrams",
    "socket_receive_buffer": "bytes", "socket_send_buffer": "bytes", "max_datagram_on_wire": "bytes", "interface_mtu": "bytes",
    "path_mtu": "bytes", "mtu_refused": "flag", "ccmid": "message id", "pccmid": "message id",
    "pending_transmissions": "messages", "pending_confirmations": "entries", "incomplete_messages": "messages",
    "delivery_queue_length": "messages", "datagrams_refused_mtu": "datagrams",
}
STATS_RULES = (("_bytes", "bytes"), ("_packets", "datagrams"), ("malformed_", "datagrams"), ("blocks_", "datagrams"),
               ("filter_", "datagrams"), ("messages_", "messages"), ("peers_", "events"))


def stats_unit(name):
    if name in STATS_UNITS:
        return STATS_UNITS[name]
    for pattern, unit in STATS_RULES:
        if name.endswith(pattern) if pattern.startswith("_") else name.startswith(pattern):
            return unit
    raise SystemExit("gen_run_schema: no unit for the statistics column %s: add it to STATS_UNITS" % name)


# ---- schema from the layouts ------------------------------------------------------------------------------------------

SCALARS = {"u": {"type": "integer", "minimum": 0}, "d": {"type": "number"}, "s": {"type": "string"}, "b": {"type": "boolean"},
           "x": {}, "null": {"type": "null"}}
UNAVAILABLE = {"$ref": "#/$defs/unavailable"}


class Docs:
    """The unit, meaning and definition links of a key, for one document."""

    def __init__(self, table, defs, fallback=None):
        self.table, self.defs, self.fallback = table, defs, fallback or {}

    def of(self, key, where):
        if key in self.table:
            return self.table[key]
        if key in self.fallback:
            return self.fallback[key]
        raise SystemExit("gen_run_schema: %s: key %r has no unit and meaning in tools/collect/fields.py" % (where, key))

    def annotate(self, schema, key, where):
        unit, text = self.of(key, where)
        schema = dict(schema)
        schema["description"] = text
        schema["x-unit"] = unit
        links = metric_pages.paths(self.defs, key, "metrics/")
        if links:
            schema["x-definition"] = links
        return schema


def build_type(t, docs, where):
    """JSON Schema of a layout type."""
    if isinstance(t, str):
        if t == "!":
            return dict(UNAVAILABLE)
        if t.endswith("?"):
            return {"anyOf": [dict(SCALARS[t[:-1]]), dict(UNAVAILABLE)]}
        return dict(SCALARS[t])
    if isinstance(t, list):
        return {"type": "array", "items": build_type(t[0], docs, where + "[]")}
    if isinstance(t, tuple):
        if t[0] == "or":
            return {"anyOf": [build_type(x, docs, where) for x in t[1:]]}
        if t[0] == "const":
            return {"const": t[1]}
        if t[0] == "fig":
            fig = build_object(t[1], docs, where)
            fig["properties"] = dict(fig["properties"])
            fig["properties"] = {"available": {"const": True, "description": "the figure was collected", "x-unit": "flag"},
                                 **fig["properties"]}
            fig["required"] = ["available"] + fig["required"]
            return {"oneOf": [fig, dict(UNAVAILABLE)]}
        raise SystemExit("gen_run_schema: %s: unknown layout %r" % (where, t[0]))
    if isinstance(t, dict):
        if "*" in t:
            return {"type": "object", "additionalProperties": build_type(t["*"], docs, where + ".*")}
        return build_object(t, docs, where)
    raise SystemExit("gen_run_schema: %s: cannot read layout %r" % (where, t))


def build_object(layout, docs, where):
    props, required = {}, []
    for key, t in layout.items():
        name = key.rstrip("?")
        if not key.endswith("?"):
            required.append(name)
        props[name] = docs.annotate(build_type(t, docs, where + "." + name), name, where + "." + name)
    return {"type": "object", "additionalProperties": False, "required": required, "properties": props}


def rename_refs(node, prefix):
    """The same schema with its internal references moved to `prefix`-named definitions."""
    if isinstance(node, dict):
        out = {}
        for k, v in node.items():
            if k == "$ref" and v.startswith("#/$defs/"):
                out[k] = "#/$defs/" + prefix + v[len("#/$defs/"):]
            else:
                out[k] = rename_refs(v, prefix)
        return out
    if isinstance(node, list):
        return [rename_refs(v, prefix) for v in node]
    return node


def strip_meta(schema):
    return {k: v for k, v in schema.items() if k not in ("$schema", "title", "x-generated-by", "x-csv-columns", "x-csv-notes")}


def parts():
    """The generated schemas of the parts: (summary, stats, verdicts)."""
    peer, stats, verdict = load("gen_peer_schema"), load("gen_stats_schema"), load("gen_verdict_docs")
    summary = json.loads(peer.build()[0])
    st = stats.build()
    vd = json.loads(verdict.build()[0])
    return summary, st, vd, verdict.build()[2]


def build():
    defs = metric_pages.definitions()
    summary, stats, verdicts, verdict_names = parts()
    cdocs = Docs(cf.FIELDS, defs)
    fdocs = Docs(cf.FINGERPRINT_FIELDS, defs, {k: cf.FIELDS[k] for k in ("available", "reason")})
    # the keys the layouts name are all documented, and every documented key is used
    for layout, table, what in ((cf.COLLECTORS, cf.FIELDS, "FIELDS"), (cf.FINGERPRINT, cf.FINGERPRINT_FIELDS, "FINGERPRINT_FIELDS")):
        used = cf.layout_keys(layout)
        if what == "FINGERPRINT_FIELDS" and used - set(table):
            raise SystemExit("gen_run_schema: fingerprint keys not in %s: %s" % (what, sorted(used - set(table))))
    unused = set(cf.FIELDS) - cf.layout_keys(cf.COLLECTORS) - {"available", "reason"} - set(cf.UNAVAILABLE_EXTRA)
    if unused:
        raise SystemExit("gen_run_schema: FIELDS lists keys no collectors layout uses: %s" % sorted(unused))
    unused = set(cf.FINGERPRINT_FIELDS) - cf.layout_keys(cf.FINGERPRINT)
    if unused:
        raise SystemExit("gen_run_schema: FINGERPRINT_FIELDS lists keys no fingerprint layout uses: %s" % sorted(unused))
    if cf.layout_keys(cf.BENCH) != set(cf.BENCH_FIELDS):
        raise SystemExit("gen_run_schema: BENCH and BENCH_FIELDS differ: %s" % sorted(cf.layout_keys(cf.BENCH) ^ set(cf.BENCH_FIELDS)))

    collectors = build_type(cf.COLLECTORS, cdocs, "collectors")
    collectors["x-collectors-version"] = None
    import common  # tools/collect/common.py
    collectors.pop("x-collectors-version")
    collectors["properties"]["collectors_version"]["const"] = common.VERSION
    fingerprint = build_type(cf.FINGERPRINT, fdocs, "fingerprint")
    fingerprint["properties"]["fingerprint_version"]["const"] = common.VERSION
    bench = build_type(cf.BENCH, Docs(cf.BENCH_FIELDS, defs), "bench")

    summary_part = rename_refs(strip_meta(summary), "")
    summary_part["properties"]["stats"] = {"$ref": "#/$defs/stats", "description": summary["properties"]["stats"]["description"]}
    stats_part = rename_refs(strip_meta(stats), "stats_")
    stats_defs = {"stats_" + k: rename_refs(v, "stats_") for k, v in stats.get("$defs", {}).items()}
    stats_part.pop("$defs", None)
    verdicts_part = strip_meta(verdicts)

    unavailable = {"type": "object", "additionalProperties": False, "required": ["available", "reason"],
                   "properties": {"available": {"const": False, "description": cf.FIELDS["available"][1]},
                                  "reason": {"type": "string", "description": cf.FIELDS["reason"][1]},
                                  **{k: {"type": {"s": "string", "u": "integer"}[t], "description": cf.FIELDS[k][1]}
                                     for k, t in cf.UNAVAILABLE_EXTRA.items()}}}
    verdict_names = list(verdict_names)
    run_verdicts = {
        "type": "object", "additionalProperties": False, "required": ["eligible", "failed", "unavailable", "verdicts"],
        "description": "The verdicts of the run, the peers' verdicts put together: a verdict is a fail if it failed at any peer, "
                       "unavailable if it could not be judged at one, a pass if some peer passed it, not applicable if none had the role",
        "properties": {
            "eligible": {"type": "boolean", "description": "Every peer is eligible and the verdicts a goodput claim rests on are a pass for the run"},
            "failed": {"type": "array", "items": {"type": "string"}, "description": "Verdicts that failed at some peer"},
            "unavailable": {"type": "array", "items": {"type": "string"}, "description": "Verdicts that could not be judged at some peer"},
            "verdicts": {"type": "object", "additionalProperties": False, "required": verdict_names,
                         "properties": {n: {"type": "string", "enum": VERDICT_STATUSES} for n in verdict_names}},
        },
    }
    peer_entry = {
        "type": "object", "additionalProperties": False, "required": ["name", "summary", "collectors", "verdicts"],
        "properties": {
            "name": {"type": "string", "description": "Name of the peer in this run; the `run_peer` column of series.csv"},
            "summary": {"$ref": "#/$defs/summary", "description": "The summary mdp_peer wrote (peer-summary.md), with the library statistics under `stats`"},
            "collectors": {"anyOf": [{"$ref": "#/$defs/collectors"}, dict(UNAVAILABLE)],
                           "description": "What the collectors read of the process and the host (run-record.md), or unavailable when none was attached"},
            "verdicts": {"$ref": "#/$defs/verdicts", "description": "The verdicts of this peer (mdp_peer --verdicts), with their evidence"},
        },
    }
    columns = [PEER_COLUMN] + stats["x-csv-columns"]
    column_docs = series_columns(stats, defs)
    props = {
        "run_schema": {"const": RUN_SCHEMA_VERSION, "description": "Version of this record layout"},
        "fingerprint": dict(fingerprint, description="What the run ran on: kernel, CPU, power, build, source revision (fingerprint.py)"),
        "peers": {"type": "array", "minItems": 1, "items": peer_entry, "description": "One entry per mdp_peer process of the run"},
        "verdicts": run_verdicts,
        "bench": dict(bench, description="What the benchmark runner knew about the run (tools/bench/run.py): sweep, variant, value, repeat, CPUs, "
                                         "power state, flags and eligibility; absent from a run taken by hand"),
        "series": {"type": "object", "additionalProperties": False, "required": ["file", "rows"],
                   "description": "The time series of the run: a CSV file next to run.json, one row per sample and scope of every peer",
                   "properties": {"file": {"const": SERIES_FILE, "description": "File name"},
                                  "rows": {"type": "integer", "minimum": 0, "description": "Data rows in the file (header not counted)"}}},
    }
    schema = {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "MDP run record (run.json)",
        "x-generated-by": "tools/gen_run_schema.py from the schemas of its parts and tools/collect/fields.py; do not edit",
        "x-schema-version": RUN_SCHEMA_VERSION,
        "x-parts": {"summary": summary["x-schema-version"], "stats": stats["x-schema-version"], "verdicts": verdicts["x-schema-version"],
                    "collectors": common.VERSION, "fingerprint": common.VERSION},
        "x-run-file": RUN_FILE,
        "x-series-file": SERIES_FILE,
        "x-series-columns": columns,
        "x-series-column-docs": column_docs,
        "x-series-notes": "The statistics time series of mdp::stats_csv_writer for every peer, one after the other: `%s` names "
                          "the peer (a name of `peers`) and the other columns are those of stats-schema.json." % PEER_COLUMN,
        "type": "object",
        "additionalProperties": False,
        "required": [n for n in props if n != "bench"],
        "properties": props,
        "$defs": {"unavailable": unavailable, "summary": summary_part, "stats": stats_part, **stats_defs,
                  "verdicts": verdicts_part, "collectors": collectors},
    }
    return schema, defs


def series_columns(stats, defs):
    docs = {PEER_COLUMN: {"unit": "text", "description": "Name of the peer the row belongs to (`peers[].name` of run.json)"}}
    counters = stats["$defs"]["counters"]["properties"]
    gauges = stats["$defs"]["gauges"]["properties"]
    io = stats["$defs"]["io"]["properties"]
    socket = stats["$defs"]["socket"]["properties"]
    peer = stats["$defs"]["peer"]["properties"]
    desc = {"schema": "Statistics schema version", "t_ms": "Time since the peer's writer was created, milliseconds",
            "scope": "`instance` (the whole instance) or `peer` (one peer of it)", "peer": "Peer number (scope peer; empty for the instance)",
            "address": "Peer address, ip:port (scope peer)"}
    for src in (counters, gauges, io, socket, peer):
        for n, p in src.items():
            if isinstance(p, dict) and "description" in p and n not in desc:
                desc[n] = p["description"]
    for n in stats["x-csv-columns"]:
        d = {"unit": stats_unit(n), "description": desc[n]}
        links = metric_pages.paths(defs, n, "metrics/")
        if links:
            d["definition"] = links
        docs[n] = d
    return docs


# ---- the markdown tables ----------------------------------------------------------------------------------------------

def cell(s):
    return str(s).replace("|", "\\|")


def type_name(t):
    if isinstance(t, str):
        if t == "!":
            return "unavailable"
        base = {"u": "integer", "d": "number", "s": "text", "b": "boolean", "x": "any", "null": "null"}[t.rstrip("?")]
        return base + (" or unavailable" if t.endswith("?") else "")
    if isinstance(t, list):
        return "list"
    if isinstance(t, tuple):
        if t[0] == "or":
            return " or ".join(type_name(x) for x in t[1:])
        if t[0] == "fig":
            return "figure"
        return "value"
    return "section" if "*" not in t else "map"


def rows_of(layout, docs, defs, path, out):
    """Table rows of a layout: path, type, unit, definition, meaning."""
    for key, t in layout.items():
        name = key.rstrip("?")
        opt = key.endswith("?")
        full = path + "." + name if path else name
        unit, text = docs.of(name, full)
        out.append((full + (" (optional)" if opt else ""), type_name(t), unit, metric_pages.links(defs, name, "metrics/"), text))
        sub = t
        if isinstance(sub, tuple) and sub[0] == "fig":
            sub = sub[1]
        elif isinstance(sub, tuple) and sub[0] == "or":
            for x in sub[1:]:
                if isinstance(x, (dict, list)):
                    sub = x
        if isinstance(sub, list):
            sub = sub[0]
            full += "[]"
        if isinstance(sub, dict) and "*" not in sub:
            rows_of(sub, docs, defs, full, out)
        elif isinstance(sub, dict):
            inner = sub["*"]
            if isinstance(inner, tuple) and inner[0] == "fig":
                inner = inner[1]
            if isinstance(inner, dict) and "*" not in inner:
                rows_of(inner, docs, defs, full + ".<name>", out)


def table(rows):
    o = ["| Field | Type | Unit | Definition | Meaning |", "| --- | --- | --- | --- | --- |"]
    for f, t, u, d, m in rows:
        o.append("| `%s` | %s | %s | %s | %s |" % (f.replace(" (optional)", ""), t + (", optional" if f.endswith("(optional)") else ""), cell(u), d, cell(m)))
    return o


def markdown(schema, defs):
    parts_v = schema["x-parts"]
    cdocs = Docs(cf.FIELDS, defs)
    fdocs = Docs(cf.FINGERPRINT_FIELDS, defs, {k: cf.FIELDS[k] for k in ("available", "reason")})
    o = [
        "# Run record",
        "",
        "Generated from the schemas of its parts and `tools/collect/fields.py` by `tools/gen_run_schema.py`; do not edit.",
        "",
        "A run is a folder with two files. `%s` is one record of everything the run produced: what it ran on, for every" % RUN_FILE,
        "peer the summary `mdp_peer` wrote, what the collectors read of its process and the host, its verdicts, and the verdicts",
        "of the run. `%s` is the statistics time series of every peer, one row per sample and scope. The machine-readable" % SERIES_FILE,
        "form of both is [run-schema.json](run-schema.json) (record layout version %d); `tools/validate_run.py DIR` checks a" % schema["x-schema-version"],
        "run against it: an unknown field, a missing field or a value of the wrong kind is an error.",
        "",
        "A figure of the collectors or of the fingerprint is a number, or `{\"available\": false, \"reason\": \"...\"}` when it could",
        "not be collected: a missing source is never written as zero. A peer run without collectors has `collectors` unavailable.",
        "",
        "Versions of the parts: summary %d, statistics %d, verdicts %d, collectors %d, fingerprint %d." % (
            parts_v["summary"], parts_v["stats"], parts_v["verdicts"], parts_v["collectors"], parts_v["fingerprint"]),
        "",
        "## `run.json`",
        "",
        "| Field | Meaning |",
        "| --- | --- |",
    ]
    for n, p in schema["properties"].items():
        o.append("| `%s` | %s |" % (n, cell(p.get("description", ""))))
    o += ["", "`peers[]` has", ""]
    o += ["| Field | Meaning |", "| --- | --- |"]
    for n, p in schema["properties"]["peers"]["items"]["properties"].items():
        o.append("| `%s` | %s |" % (n, cell(p.get("description", ""))))
    o += ["", "`verdicts` has `eligible`, `failed`, `unavailable` and `verdicts` (the status of each verdict: %s)." % ", ".join(
        "`%s`" % v for v in schema["properties"]["verdicts"]["properties"]["verdicts"]["required"]),
        "",
        "The parts are described where their sources are:",
        "",
        "| Part | Where |",
        "| --- | --- |",
        "| `peers[].summary` | [peer-summary.md](peer-summary.md): every field with its unit, the metrics that define it and whether it is valid on one host only; `stats` is the library statistics ([statistics.md](statistics.md), [stats-schema.json](stats-schema.json)) |",
        "| `peers[].verdicts` | [metrics/verdict-fields.md](metrics/verdict-fields.md), definitions in [metrics/13-verdicts.md](metrics/13-verdicts.md) |",
        "| `peers[].collectors` | below |",
        "| `fingerprint` | below |",
        "| `bench` | below |",
        "| `series.csv` | below |",
        "",
        "## `series.csv`",
        "",
        "Header `%s`, then one row per sample of every peer, in the order of `peers`. %s" % (",".join(schema["x-series-columns"][:6]) + ",...", schema["x-series-notes"]),
        "",
        "| Column | Unit | Definition | Meaning |",
        "| --- | --- | --- | --- |",
    ]
    for n in schema["x-series-columns"]:
        d = schema["x-series-column-docs"][n]
        links = ", ".join("[`%s`](%s)" % (x.split("#")[1], x) for x in d.get("definition", []))
        o.append("| `%s` | %s | %s | %s |" % (n, d["unit"], links, cell(d["description"])))
    rows = []
    rows_of(cf.COLLECTORS, cdocs, defs, "", rows)
    o += ["", "## Collectors (`peers[].collectors`)", "",
          "What `tools/collect` read of the process from outside (`/proc`, `ss`, `perf stat`) and of the host's counters over the run;",
          "a key marked optional is absent when it has no value, and every figure may be unavailable (see above).", ""]
    o += table(rows)
    rows = []
    rows_of(cf.FINGERPRINT, fdocs, defs, "", rows)
    o += ["", "## Fingerprint (`fingerprint`)", "",
          "What the run ran on, read from the host and never changed; names that identify the host or its user are not recorded.", ""]
    o += table(rows)
    rows = []
    rows_of(cf.BENCH, Docs(cf.BENCH_FIELDS, defs), defs, "", rows)
    o += ["", "## Benchmark section (`bench`)", "",
          "What the benchmark runner (`tools/bench/run.py`) knew about the run besides what it measured; absent from a run taken by hand.",
          "A run is a result only when `orientation_only` is false and `eligible` is true; a run taken with the `--quick` override",
          "(`quick` is not null) is never a result.", ""]
    o += table(rows)
    o.append("")
    return "\n".join(o)


def main():
    schema, defs = build()
    j = json.dumps(schema, indent=2) + "\n"
    m = markdown(schema, defs)
    if "--check" in sys.argv[1:]:
        bad = 0
        for path, content in ((OUT_JSON, j), (OUT_MD, m)):
            current = open(path).read() if os.path.exists(path) else ""
            if current != content:
                sys.stderr.write("gen_run_schema: %s is out of date; run tools/gen_run_schema.py\n" % path)
                bad = 1
        return bad
    open(OUT_JSON, "w").write(j)
    open(OUT_MD, "w").write(m)
    return 0


if __name__ == "__main__":
    sys.exit(main())
