#!/usr/bin/env python3
"""validate_run.py RUN_DIR | RUN.JSON [--series SERIES.CSV] [--schema docs/run-schema.json] [--quiet]

Validates a run record against the generated schema (docs/run-schema.json), standard library only. A run is a folder with
`run.json` and `series.csv` (docs/run-record.md); given a file, the series is the `series.csv` next to it.

  1. run.json is checked against the schema: an unknown field, a missing field, a value of the wrong kind or an unlisted
     status is an error; a figure of the collectors is a number or an unavailable figure with a reason;
  2. series.csv has exactly the columns of the schema, every cell is an integer where the column counts something, the
     rows are those the record says (`series.rows`), every row belongs to a peer of the record and every peer has rows,
     and `t_ms` never goes back within a peer;
  3. the record agrees with itself: peer names are unique, the verdicts of the run are the peers' verdicts put together,
     and each peer's summary says what its verdicts and its collectors say (tools/verify_run.py cross_check).

Exit status 0: valid; 1: invalid (every error is printed); 2: the files cannot be read. The runner of the benchmarks calls
`validate(run_dir)` and refuses a run that does not validate.
"""
import argparse
import csv
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
SCHEMA = os.path.join(ROOT, "docs", "run-schema.json")
sys.path.insert(0, HERE)

MAX_ERRORS = 200


def resolve(ref, root):
    node = root
    for part in ref.lstrip("#/").split("/"):
        node = node[part]
    return node


def type_ok(t, v):
    if t == "integer":
        return isinstance(v, int) and not isinstance(v, bool)
    if t == "number":
        return isinstance(v, (int, float)) and not isinstance(v, bool) and not (isinstance(v, float) and not math.isfinite(v))
    if t == "string":
        return isinstance(v, str)
    if t == "boolean":
        return isinstance(v, bool)
    if t == "array":
        return isinstance(v, list)
    if t == "object":
        return isinstance(v, dict)
    if t == "null":
        return v is None
    raise ValueError("unknown type %r" % t)


def check(value, schema, root, path, errors):
    """Appends the errors of `value` against `schema` (the subset of JSON Schema the generated files use)."""
    if "$ref" in schema:
        check(value, resolve(schema["$ref"], root), root, path, errors)
        return
    if "const" in schema and (value != schema["const"] or type(value) is not type(schema["const"])):
        errors.append("%s: expected %r, got %r" % (path, schema["const"], value))
        return
    if "enum" in schema and value not in schema["enum"]:
        errors.append("%s: %r is not one of %s" % (path, value, schema["enum"]))
        return
    for key in ("oneOf", "anyOf"):
        if key in schema:
            tries = []
            for branch in schema[key]:
                errs = []
                check(value, branch, root, path, errs)
                tries.append(errs)
            valid = [e for e in tries if not e]
            if key == "oneOf" and len(valid) > 1:
                errors.append("%s: matches more than one of the alternatives" % path)
            elif not valid:
                errors.extend(min(tries, key=len))
            return
    t = schema.get("type")
    if t is not None and not type_ok(t, value):
        errors.append("%s: expected %s, got %s" % (path, t, "null" if value is None else type(value).__name__))
        return
    if t == "integer" and "minimum" in schema and value < schema["minimum"]:
        errors.append("%s: %r is below the minimum %r" % (path, value, schema["minimum"]))
    elif t == "array":
        if len(value) < schema.get("minItems", 0):
            errors.append("%s: fewer than %d items" % (path, schema["minItems"]))
        if "items" in schema:
            for i, v in enumerate(value):
                check(v, schema["items"], root, "%s[%d]" % (path, i), errors)
    elif t == "object":
        for k in schema.get("required", []):
            if k not in value:
                errors.append("%s: missing %s" % (path, k))
        props = schema.get("properties", {})
        extra = schema.get("additionalProperties", True)
        for k, v in value.items():
            if k in props:
                check(v, props[k], root, "%s.%s" % (path, k), errors)
            elif extra is False:
                errors.append("%s: unknown field %s" % (path, k))
            elif isinstance(extra, dict):
                check(v, extra, root, "%s.%s" % (path, k), errors)


def check_series(path, record, schema):
    """Errors of series.csv against the schema and the record."""
    errors = []
    cols = schema["x-series-columns"]
    names = [p["name"] for p in record["peers"]]
    with open(path, newline="") as f:
        rows = list(csv.reader(f))
    if not rows or rows[0] != cols:
        return ["%s: the header is not the columns of the schema" % os.path.basename(path)]
    body = rows[1:]
    if len(body) != record["series"]["rows"]:
        errors.append("series.csv has %d rows, run.json says %d" % (len(body), record["series"]["rows"]))
    text_columns = {"run_peer", "scope", "address"}
    seen, last_t = set(), {}
    for i, row in enumerate(body, start=2):
        where = "series.csv line %d" % i
        if len(row) != len(cols):
            errors.append("%s: %d cells, expected %d" % (where, len(row), len(cols)))
            continue
        r = dict(zip(cols, row))
        if r["run_peer"] not in names:
            errors.append("%s: run_peer %r is not a peer of the run" % (where, r["run_peer"]))
            continue
        seen.add(r["run_peer"])
        if r["scope"] not in ("instance", "peer"):
            errors.append("%s: scope %r" % (where, r["scope"]))
        for c in cols:
            if c in text_columns:
                continue
            if r[c] == "":
                continue
            try:
                v = int(r[c])
            except ValueError:
                errors.append("%s: %s is not an integer: %r" % (where, c, r[c]))
                continue
            if v < 0:
                errors.append("%s: %s is negative" % (where, c))
        if r["schema"] != str(schema["x-parts"]["stats"]):
            errors.append("%s: statistics schema version %r, the record has %s" % (where, r["schema"], schema["x-parts"]["stats"]))
        try:
            t = int(r["t_ms"])
        except ValueError:
            continue
        if t < last_t.get(r["run_peer"], 0):
            errors.append("%s: t_ms goes back for %s" % (where, r["run_peer"]))
        last_t[r["run_peer"]] = t
    for n in names:
        if n not in seen:
            errors.append("series.csv has no row of peer %s" % n)
    return errors[:MAX_ERRORS]


def check_consistency(record):
    """Errors of the record against itself."""
    import verify_run  # tools/verify_run.py (reads the product's schema checker in tests/)

    errors = []
    names = [p["name"] for p in record["peers"]]
    if len(set(names)) != len(names):
        errors.append("peer names are not unique: %s" % names)
    docs = [p["verdicts"] for p in record["peers"]]
    combined = verify_run.combine(docs)
    rv = record["verdicts"]
    if rv["verdicts"] != combined:
        errors.append("verdicts of the run %s are not the peers' put together %s" % (rv["verdicts"], combined))
    eligible = all(d["eligible"] for d in docs) and all(combined[n] == "pass" for n in verify_run.CLAIM)
    if rv["eligible"] != eligible:
        errors.append("eligible is %s, the verdicts say %s" % (rv["eligible"], eligible))
    if rv["failed"] != [n for n, s in combined.items() if s == "fail"]:
        errors.append("failed is %s, the verdicts say %s" % (rv["failed"], [n for n, s in combined.items() if s == "fail"]))
    if rv["unavailable"] != [n for n, s in combined.items() if s == "unavailable"]:
        errors.append("unavailable is %s, the verdicts say %s" % (rv["unavailable"], [n for n, s in combined.items() if s == "unavailable"]))
    for p in record["peers"]:
        collectors = p["collectors"] if p["collectors"].get("available", True) else None
        for e in verify_run.cross_check(p["verdicts"], p["summary"], collectors):
            errors.append("peer %s: %s" % (p["name"], e))
    return errors


def validate_record(record, series_path, schema):
    """Errors of a loaded record and its series file against the schema."""
    errors = []
    check(record, schema, schema, "$", errors)
    if errors:
        return errors[:MAX_ERRORS]
    errors += check_series(series_path, record, schema)
    errors += check_consistency(record)
    return errors[:MAX_ERRORS]


def validate(path, series=None, schema_path=SCHEMA):
    """Errors of a run: `path` is the run folder or run.json. Raises OSError, ValueError when a file cannot be read."""
    run_json = os.path.join(path, "run.json") if os.path.isdir(path) else path
    series = series or os.path.join(os.path.dirname(run_json), "series.csv")
    with open(schema_path) as f:
        schema = json.load(f)
    with open(run_json) as f:
        record = json.load(f)
    return validate_record(record, series, schema)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("run")
    ap.add_argument("--series")
    ap.add_argument("--schema", default=SCHEMA)
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()
    try:
        errors = validate(a.run, a.series, a.schema)
    except (OSError, ValueError) as e:
        print("validate_run: %s" % e, file=sys.stderr)
        return 2
    for e in errors:
        print("validate_run: " + e, file=sys.stderr)
    if not errors and not a.quiet:
        print("validate_run: %s is valid" % a.run)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
