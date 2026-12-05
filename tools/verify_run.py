#!/usr/bin/env python3
"""verify_run.py [--peer MDP_PEER] [--summary FILE ...] [--json OUT] VERDICTS.json [VERDICTS.json ...]

Post-run check of the verdicts of a run: one verdict document per peer (`mdp_peer --verdicts`), in any order.

  1. each document is validated against docs/verdict-schema.json (shape, status values, the schema version);
  2. its evidence is evaluated again by `mdp_peer --evaluate`, the one place the rules are written, and the answer must
     equal the document: a peer that said pass where the rules say fail (or the reverse) is an error, not a verdict;
  3. when the peer's summary is at hand (`--summary`, or `B.json` next to `B.verdicts.json`) the summary must say what the
     verdicts say: exit status, failure text, label of the rates, verification_clean, the counts of the evidence, the
     library's counters; a collectors document (tools/collect) must agree on the resident memory;
  4. the peers are put together: a verdict is a fail if it failed at any peer, unavailable if it could not be judged at
     one, a pass if some peer passed it, not applicable if none had the role; the run is **eligible for goodput claims**
     when every peer is eligible and the five claim verdicts (integrity, unique_delivery, loss_accounting,
     eventual_completion, no_library_failure) are a pass for the run; for a sender and a receiver the messages the
     sender sent also equal what the receiver verified.

Exit status: 0 eligible, 1 not eligible (a verdict failed or could not be judged), 2 the documents are invalid or
disagree with the rules or with the summaries (the check itself failed). A run with a failed verdict makes no goodput claim.
"""
import argparse
import csv
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import check_stats_output  # noqa: E402  (the schema checker of the statistics tests)

SCHEMA = os.path.join(ROOT, "docs", "verdict-schema.json")
CLAIM = ("integrity", "unique_delivery", "loss_accounting", "eventual_completion", "no_library_failure")
PAGE = 4096  # bytes


def counting_error(cpus=None):
    """The most two reads of one process's resident size may differ by with nothing wrong, bytes: the kernel keeps the counts per CPU and folds them into the
    process's total in batches of `max(32, 2 x CPUs)` pages, and /proc/<pid>/statm (the peer's series) and /proc/<pid>/status (the collectors' peak) add them
    up differently, so each is off by the counts not yet folded: at most CPUs x batch pages. `cpus` is the host's online CPUs (the host that checks the run)."""
    n = cpus or os.cpu_count() or 1
    return n * max(32, 2 * n) * PAGE


def load_schema():
    with open(SCHEMA) as f:
        return json.load(f)


def validate(doc, schema):
    """Errors of a verdict document against the generated schema."""
    errors = []
    check_stats_output.check(doc, schema, schema, "$", errors)
    return errors


def evaluate_again(doc, peer):
    """The document `mdp_peer --evaluate` makes of the evidence of `doc`."""
    import tempfile

    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        json.dump(doc, f)
        path = f.name
    try:
        p = subprocess.run([peer, "--evaluate", path], capture_output=True, text=True)
    finally:
        os.unlink(path)
    if p.returncode not in (0, 1):
        raise RuntimeError("mdp_peer --evaluate failed (%d): %s" % (p.returncode, p.stderr.strip()))
    return json.loads(p.stdout)


def disagreements(doc, again):
    """What differs between the stored verdicts and the evaluation of their evidence."""
    out = []
    for key in ("eligible", "failed", "unavailable"):
        if doc[key] != again[key]:
            out.append("%s: stored %r, evaluated %r" % (key, doc[key], again[key]))
    for name, v in again["verdicts"].items():
        if doc["verdicts"][name] != v:
            out.append("verdict %s: stored %r, evaluated %r" % (name, doc["verdicts"][name], v))
    return out


def cross_check(doc, s, collectors=None):
    """What differs between a verdict document and the summary (JSON, with its "stats") of the same peer, and the
    collectors' document of its process when there is one."""
    bad = []
    v, ev = doc["verdicts"], doc["evidence"]
    failed = [n for n, x in v.items() if x["status"] == "fail"]
    if s["exit_status"] != (1 if failed else 0):
        bad.append("exit status %d with failed verdicts %s" % (s["exit_status"], failed))
    if s["failure"] != "; ".join(v[n]["detail"] for n in failed):
        bad.append("failure %r is not the detail of the failed verdicts" % s["failure"])
    if s["primary_label"] == "goodput" and not doc["eligible"]:
        bad.append("goodput label on a run that is not eligible")
    clean = s["verify"] and all(v[n]["status"] != "fail" for n in ("integrity", "unique_delivery", "loss_accounting"))
    if s["verification_clean"] != clean:
        bad.append("verification_clean %s but the verdicts say %s" % (s["verification_clean"], clean))
    for field, key in (("rx_messages", "rx_messages"), ("rx_verified", "rx_verified"), ("rx_mismatches", "rx_mismatches"),
                       ("rx_duplicates", "rx_duplicates"), ("rx_missing", "rx_missing"), ("app_timed_out", "tx_timed_out"),
                       ("app_restarted", "tx_peer_restarted"), ("app_refused", "tx_refused"), ("requests_sent", "requests_sent"),
                       ("responses_received", "responses_received")):
        # (a run recorded before refusals existed has no such field: 0)
        if ev.get(field, 0) != s.get(key, 0):
            bad.append("evidence %s %d != summary %s %d" % (field, ev.get(field, 0), key, s.get(key, 0)))
    if s["drain_completed"] != (ev["drain_completed"] and ev["library_quiet"]):
        bad.append("drain_completed differs from the evidence")
    c = s["stats"]["counters"]
    for field, key in (("lib_messages_delivered", "messages_delivered"), ("lib_confirmed_received", "messages_confirmed_received"),
                       ("lib_timed_out", "messages_timed_out"), ("lib_peer_restarted", "messages_peer_restarted"), ("lib_refused", "messages_refused_by_peer"),
                       ("lib_window_anomalies", "window_anomalies")):
        if ev.get(field, 0) != c.get(key, 0):
            bad.append("evidence %s %d != library %s %d" % (field, ev.get(field, 0), key, c.get(key, 0)))
    # the same quantity, measured by two tools: the collectors' resident memory (VmHWM, sampled from outside)
    proc = (collectors or {}).get("process") or {}
    if proc.get("available") and ev["rss_available"] and ev["series"]:
        seen = max(x["rss_bytes"] for x in ev["series"])
        peak = proc["rss_peak_bytes"]
        if seen > peak * 1.02 + counting_error():
            bad.append("the series reads %d bytes resident, the collectors' peak is %d" % (seen, peak))
    return bad


def csv_check(doc, path):
    """The one-row summary CSV says what the verdicts say."""
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    if len(rows) != 1:
        return ["%s: %d rows, expected 1" % (path, len(rows))]
    r = rows[0]
    failed = [n for n, x in doc["verdicts"].items() if x["status"] == "fail"]
    bad = []
    if int(r["exit_status"]) != (1 if failed else 0):
        bad.append("summary CSV exit_status %s with failed verdicts %s" % (r["exit_status"], failed))
    if r["failure"] != "; ".join(doc["verdicts"][n]["detail"] for n in failed):
        bad.append("summary CSV failure %r is not the detail of the failed verdicts" % r["failure"])
    return bad


def combine(docs):
    """The verdicts of a run made of several peers."""
    out = {}
    for name in docs[0]["verdicts"]:
        statuses = [d["verdicts"][name]["status"] for d in docs]
        if "fail" in statuses:
            out[name] = "fail"
        elif "unavailable" in statuses:
            out[name] = "unavailable"
        elif "pass" in statuses:
            out[name] = "pass"
        else:
            out[name] = "not_applicable"
    return out


def pair_check(docs, summaries):
    """A sender and a receiver of one stream: what the sender sent, the receiver verified."""
    senders = [s for s in summaries if s and s["role"] == "sender"]
    receivers = [s for s in summaries if s and s["role"] == "receiver"]
    if len(senders) != 1 or len(receivers) != 1 or len(summaries) != 2 or any(s is None for s in summaries):
        return []
    tx, rx = senders[0], receivers[0]
    if tx["pattern"] != "uni" or rx["rx_sources"] != 1 or "," in tx["destinations"]:
        return []
    bad = []
    # the receiver counts up to the end marker the sender sent: what was sent is what arrived or is missing
    if tx["eos_sent"] and rx["rx_sources_ended"] and tx["tx_messages"] != rx["rx_verified"] + rx["rx_missing"]:
        bad.append("the sender sent %d messages, the receiver verified %d and misses %d" %
                   (tx["tx_messages"], rx["rx_verified"], rx["rx_missing"]))
    return bad


def check_run(paths, peer, summaries=None, collectors=None):
    """Returns (report, ok): the run's verdicts, `ok` False when the documents or the tools disagree. `collectors` is the
    collectors' document of each peer (or None), in the order of `paths`."""
    schema = load_schema()
    errors = []
    docs, sums = [], []
    for i, path in enumerate(paths):
        with open(path) as f:
            doc = json.load(f)
        docs.append(doc)
        label = os.path.basename(path)
        for e in validate(doc, schema):
            errors.append("%s: schema: %s" % (label, e))
        if doc.get("verdict_schema") != schema["x-schema-version"]:
            errors.append("%s: verdict_schema %r, this tool reads %r" % (label, doc.get("verdict_schema"), schema["x-schema-version"]))
    if errors:
        return {"errors": errors}, False
    for i, (path, doc) in enumerate(zip(paths, docs)):
        label = os.path.basename(path)
        for e in disagreements(doc, evaluate_again(doc, peer)):
            errors.append("%s: the rules say otherwise: %s" % (label, e))
        spath = summaries[i] if summaries and i < len(summaries) else None
        if spath is None and path.endswith(".verdicts.json"):
            guess = path[: -len(".verdicts.json")] + ".json"
            spath = guess if os.path.exists(guess) else None
        s = None
        if spath:
            with open(spath) as f:
                s = json.load(f)
            for e in cross_check(doc, s, collectors[i] if collectors and i < len(collectors) else None):
                errors.append("%s: summary %s: %s" % (label, os.path.basename(spath), e))
            guess = spath[:-len(".json")] + ".summary.csv" if spath.endswith(".json") else None
            if guess and os.path.exists(guess):
                for e in csv_check(doc, guess):
                    errors.append("%s: %s" % (label, e))
        sums.append(s)
    errors += pair_check(docs, sums)
    combined = combine(docs)
    eligible = all(d["eligible"] for d in docs) and all(combined[n] == "pass" for n in CLAIM)
    report = {
        "eligible": eligible and not errors,
        "verdicts": combined,
        "peers": [{"file": os.path.basename(p), "eligible": d["eligible"], "failed": d["failed"], "unavailable": d["unavailable"],
                   "verdicts": {n: v["status"] for n, v in d["verdicts"].items()},
                   "details": {n: v["detail"] for n, v in d["verdicts"].items() if v["status"] in ("fail", "unavailable")}}
                  for p, d in zip(paths, docs)],
        "errors": errors,
    }
    return report, not errors


def render(report):
    lines = []
    for p in report.get("peers", []):
        lines.append("%s: %s" % (p["file"], ", ".join("%s %s" % (n, s) for n, s in p["verdicts"].items())))
        for n, why in p["details"].items():
            lines.append("    %s: %s" % (n, why))
    if "verdicts" in report:
        lines.append("run: " + ", ".join("%s %s" % (n, s) for n, s in report["verdicts"].items()))
        lines.append("run %s for goodput claims" % ("ELIGIBLE" if report["eligible"] else "INELIGIBLE"))
    for e in report["errors"]:
        lines.append("ERROR: " + e)
    return "\n".join(lines)


def find_peer(given):
    for cand in (given, os.environ.get("MDP_PEER"), os.path.join(ROOT, "build", "src", "peer", "mdp_peer")):
        if cand and os.path.exists(cand):
            return cand
    sys.exit("verify_run: no mdp_peer (give --peer, set MDP_PEER, or build/src/peer/mdp_peer)")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("verdicts", nargs="+")
    ap.add_argument("--peer")
    ap.add_argument("--summary", action="append")
    ap.add_argument("--json", help="write the report here")
    a = ap.parse_args()
    try:
        report, ok = check_run(a.verdicts, find_peer(a.peer), a.summary)
    except (OSError, ValueError, RuntimeError, KeyError) as e:
        print("verify_run: %s" % e, file=sys.stderr)
        return 2
    print(render(report))
    if a.json:
        with open(a.json, "w") as f:
            json.dump(report, f, indent=1)
    if not ok:
        return 2
    return 0 if report["eligible"] else 1


if __name__ == "__main__":
    sys.exit(main())
