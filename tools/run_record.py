"""Puts the files of a run together into the run record: `run.json` and `series.csv` (docs/run-record.md).

    import run_record
    record, series = run_record.build(peers, fingerprint, mdp_peer)
    run_record.write(out_dir, record, series)

`peers` is a list of dicts: `name` (unique in the run), `json` (the file written by `mdp_peer --json`), `csv` (`--csv`),
`verdicts` (`--verdicts`) and optionally `collectors` (the document of tools/collect). The verdicts of the run are those of
tools/verify_run.py (each peer's evidence evaluated again by `mdp_peer --evaluate`, the peers put together); a disagreement
between the files is a RunRecordError, not a record. This is what the benchmark runner and tools/collect/run_collected.py
call; tools/validate_run.py checks the result against docs/run-schema.json.
"""
import csv
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import verify_run  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, ".."))
SCHEMA = os.path.join(ROOT, "docs", "run-schema.json")
UNAVAILABLE_COLLECTORS = {"available": False, "reason": "no collectors were attached to this peer"}


class RunRecordError(Exception):
    pass


def load_schema(path=SCHEMA):
    with open(path) as f:
        return json.load(f)


def series_rows(peers, columns):
    """The rows of series.csv: the CSV of every peer behind a `run_peer` column; the header of each must be the stats columns."""
    out = []
    for p in peers:
        with open(p["csv"], newline="") as f:
            rows = list(csv.reader(f))
        if not rows or rows[0] != columns:
            raise RunRecordError("%s: the header is not the columns of the statistics schema" % p["csv"])
        out += [[p["name"]] + r for r in rows[1:]]
    return out


def build(peers, fingerprint, mdp_peer, schema=None):
    """(record, series text) of a run, or RunRecordError."""
    schema = schema or load_schema()
    names = [p["name"] for p in peers]
    if len(set(names)) != len(names):
        raise RunRecordError("peer names are not unique: %s" % names)
    report, ok = verify_run.check_run([p["verdicts"] for p in peers], mdp_peer, [p["json"] for p in peers],
                                      [p.get("collectors") for p in peers])
    if not ok:
        raise RunRecordError("the verdicts of the run disagree with the rules or the summaries: " + "; ".join(report["errors"]))
    entries = []
    for p in peers:
        with open(p["json"]) as f:
            summary = json.load(f)
        with open(p["verdicts"]) as f:
            verdicts = json.load(f)
        entries.append({"name": p["name"], "summary": summary, "collectors": p.get("collectors") or dict(UNAVAILABLE_COLLECTORS),
                        "verdicts": verdicts})
    combined = report["verdicts"]
    columns = schema["x-series-columns"]
    rows = series_rows(peers, columns[1:])
    record = {
        "run_schema": schema["x-schema-version"],
        "fingerprint": fingerprint,
        "peers": entries,
        "verdicts": {"eligible": report["eligible"], "failed": [n for n, s in combined.items() if s == "fail"],
                     "unavailable": [n for n, s in combined.items() if s == "unavailable"], "verdicts": combined},
        "series": {"file": schema["x-series-file"], "rows": len(rows)},
    }
    lines = [",".join(columns)]
    for r in rows:
        lines.append(",".join(_cell(c) for c in r))
    return record, "\n".join(lines) + "\n"


def _cell(s):
    if any(c in s for c in ',"\n'):
        return '"' + s.replace('"', '""') + '"'
    return s


def write(out_dir, record, series, schema=None):
    """Writes run.json and series.csv into `out_dir` (made if missing); returns the path of run.json."""
    schema = schema or load_schema()
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, schema["x-run-file"])
    with open(path, "w") as f:
        json.dump(record, f, indent=1)
        f.write("\n")
    with open(os.path.join(out_dir, schema["x-series-file"]), "w") as f:
        f.write(series)
    return path
