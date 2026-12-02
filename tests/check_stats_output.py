#!/usr/bin/env python3
"""check_stats_output.py SCHEMA JSON CSV

Checks a document written by mdp::stats_to_json() and a time series written by
mdp::stats_csv_writer against the generated schema file, with the standard
library only: the JSON against the (small) subset of JSON Schema the schema
uses, the CSV header against x-csv-columns, every cell against its column.
"""
import csv
import json
import sys


def resolve(ref, root):
    node = root
    for part in ref.lstrip("#/").split("/"):
        node = node[part]
    return node


def check(value, schema, root, path, errors):
    if "$ref" in schema:
        schema = resolve(schema["$ref"], root)
    if "const" in schema and value != schema["const"]:
        errors.append("%s: expected %r, got %r" % (path, schema["const"], value))
    t = schema.get("type")
    if t == "integer":
        if not isinstance(value, int) or isinstance(value, bool):
            errors.append("%s: not an integer: %r" % (path, value))
        elif value < schema.get("minimum", value):
            errors.append("%s: below minimum" % path)
    elif t == "string":
        if not isinstance(value, str):
            errors.append("%s: not a string" % path)
    elif t == "array":
        if not isinstance(value, list):
            errors.append("%s: not an array" % path)
        else:
            for i, v in enumerate(value):
                check(v, schema["items"], root, "%s[%d]" % (path, i), errors)
    elif t == "object":
        if not isinstance(value, dict):
            errors.append("%s: not an object" % path)
            return
        for k in schema.get("required", []):
            if k not in value:
                errors.append("%s: missing %s" % (path, k))
        props = schema.get("properties", {})
        for k, v in value.items():
            if k not in props:
                if schema.get("additionalProperties") is False:
                    errors.append("%s: unexpected %s" % (path, k))
            else:
                check(v, props[k], root, "%s.%s" % (path, k), errors)


def main():
    schema_path, json_path, csv_path = sys.argv[1:4]
    schema = json.load(open(schema_path))
    errors = []

    doc = json.load(open(json_path))
    check(doc, schema, schema, "$", errors)
    if doc["peer_count"] != len(doc["peers"]):
        errors.append("peer_count differs from the number of peers")
    c = doc["counters"]
    if c["rx_packets"] != sum(c["rx_%s_packets" % k] for k in ("data", "confirmation", "heartbeat", "other", "malformed")):
        errors.append("rx_packets is not the sum of the classes (instance stopped, must be exact)")

    cols = schema["x-csv-columns"]
    with open(csv_path, newline="") as f:
        rows = list(csv.reader(f))
    if not rows or rows[0] != cols:
        errors.append("CSV header differs from x-csv-columns")
    else:
        body = rows[1:]
        npeers = len(doc["peers"])
        if len(body) != 2 * (1 + npeers):
            errors.append("expected %d rows, got %d" % (2 * (1 + npeers), len(body)))
        peer_gauges = [n for n in cols if n in ("ccmid", "pccmid")]
        io_cols = [n for n in cols if n.startswith(("recvmmsg_", "sendmmsg_"))]
        last_t = -1
        for i, row in enumerate(body):
            if len(row) != len(cols):
                errors.append("row %d has %d cells" % (i, len(row)))
                continue
            r = dict(zip(cols, row))
            if int(r["schema"]) != schema["x-schema-version"]:
                errors.append("row %d: schema version" % i)
            t = int(r["t_ms"])
            if t < last_t:
                errors.append("row %d: t_ms goes back" % i)
            last_t = t
            if r["scope"] == "instance":
                skip = {"peer", "address"} | set(peer_gauges)
            elif r["scope"] == "peer":
                skip = set(io_cols)
            else:
                errors.append("row %d: scope %r" % (i, r["scope"]))
                continue
            for name in cols[5:]:
                if name in skip:
                    if r[name] != "":
                        errors.append("row %d: %s should be empty" % (i, name))
                else:
                    try:
                        int(r[name])
                    except ValueError:
                        errors.append("row %d: %s is not an integer: %r" % (i, name, r[name]))
    for e in errors:
        print("check_stats_output: " + e, file=sys.stderr)
    return 1 if errors else 0


sys.exit(main())
