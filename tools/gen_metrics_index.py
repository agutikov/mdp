#!/usr/bin/env python3
"""Generates docs/metrics/README.md, the index of the metric catalogue, from the pages docs/metrics/NN-*.md.

  tools/gen_metrics_index.py           rewrite docs/metrics/README.md
  tools/gen_metrics_index.py --check   fail if it is out of date or the pages break a rule

A page is `NN-name.md`: a title line, one summary line, free text, then one section per metric:

  ### `metric_id`
  definition ...
  - **Unit:** ...
  - **Measured:** library, peer or an external tool
  - **Names:** `counter`, `field` ...    every name must exist (stats.h, summary.h, config keys, tools/collect/fields.py)
  - **Status:** available | partly | not available
  - **Missing:** what is not exported (required unless available)
  - **Cost:** what collecting it costs
  - **Check:** `check_id` ...            every id must exist in tests/metrics/metric_checks.py
  - **Headline:** yes                    optional

The rules checked in both modes: pages numbered 00.. without a gap; every metric has every field;
names and check ids exist; every check is used by some metric; every backticked identifier in the
pages is a known name; relative links resolve; docs/README.md lists the index.
"""
import importlib.util
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DOCS = os.path.join(ROOT, "docs", "metrics")
OUT = os.path.join(DOCS, "README.md")
STATS_H = os.path.join(ROOT, "include", "mdp", "stats.h")
CHECKS_PY = os.path.join(ROOT, "tests", "metrics", "metric_checks.py")
MESON = os.path.join(ROOT, "tests", "meson.build")

FIELDS = ("Unit", "Measured", "Names", "Status", "Cost", "Check")
STATUSES = ("available", "partly", "not available")

# Identifiers the pages may use that are neither counters nor summary fields: events, states,
# values of fields, library constants, configuration keys not in the table of keys, names of files.
EXTRA = {
    "steady_clock", "received_by_peer", "delivered_by_peer", "delivery_timeout", "queue_full", "peer_restarted",
    "open_loop", "closed_loop", "receive_only", "rx_verified", "tx_confirmed", "goodput", "wire_rate", "datagram_header_size",
    "stats_snapshot", "stats_csv_writer", "mdp_peer", "loss_filter", "recvmmsg", "sendmmsg", "perf_event_paranoid",
    "proc", "nstat", "pidstat", "hdr_histogram", "udp_shim", "tc_netem", "mallinfo2", "getrusage", "block_size",
    "on_error", "verdict_schema", "not_applicable", "latency", "trace", "latency_histograms", "recovery", "fault_rule", "fault_action", "message_trace", "sources", "max_incomplete_messages", "send_ts", "complete_confirmed_msg_id", "peers_complete_confirmed_msg_id",
}


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


def known_names():
    names = set(EXTRA)
    text = open(STATS_H).read()
    for macro in ("MDP_COUNTERS", "MDP_IO_COUNTERS", "MDP_SOCKET_SIZES", "MDP_GAUGES", "MDP_PEER_GAUGES", "MDP_LATENCY_KINDS", "MDP_RECOVERY_TIMES", "MDP_RECOVERY_COUNTS", "MDP_RECOVERY_SCALARS", "MDP_COUNT_FIELDS",
                  "MDP_LATENCY_FIELDS", "MDP_TRACE_FIELDS"):
        m = re.search(r"#define %s\(X\)((?:[^\n]*\\\n)*[^\n]*)" % macro, text)
        names |= set(re.findall(r"X\((\w+),", m.group(1)))
    peer = load(os.path.join(ROOT, "tools", "gen_peer_schema.py"), "gen_peer_schema")
    names |= {f[0] for f in peer.fields(open(peer.HEADER).read())}
    keys = open(os.path.join(ROOT, "docs", "config-keys.md")).read()
    names |= set(re.findall(r"^\| `(\w+)` \|", keys, re.M))
    names |= set(load(os.path.join(ROOT, "tools", "collect", "fields.py"), "collect_fields").FIELDS)
    names |= {n for n, _, _ in load(os.path.join(ROOT, "tools", "gen_verdict_docs.py"), "gen_verdict_docs").fields()}
    return names


def pages():
    out = []
    for f in sorted(os.listdir(DOCS)):
        m = re.match(r"(\d\d)-([a-z0-9-]+)\.md$", f)
        if m:
            out.append((int(m.group(1)), f))
    return out


def parse(path, errors):
    text = open(path).read()
    lines = text.split("\n")
    title = lines[0][2:] if lines and lines[0].startswith("# ") else None
    if title is None:
        errors.append("%s: first line must be '# title'" % path)
        title = ""
    body = [l for l in lines[1:] if l.strip()]
    summary = body[0] if body else ""
    if summary.startswith("#") or summary.startswith("-"):
        errors.append("%s: the line after the title must be a one-line summary" % path)
    metrics = []
    cur = None
    for line in lines:
        m = re.match(r"### `(\w+)`", line)
        if m:
            cur = {"id": m.group(1), "fields": {}, "text": []}
            metrics.append(cur)
            continue
        if line.startswith("#"):
            cur = None
        if cur is None:
            continue
        m = re.match(r"- \*\*(\w+):\*\* (.*)$", line)
        if m:
            cur["fields"][m.group(1)] = m.group(2).strip()
        cur["text"].append(line)
    return title, summary, metrics, text


EXTERNAL_DOCS = {
    "percentile_reference": "The percentile estimate of the log-linear histogram is within its stated bound of an exact sorted reference (seeded random, two-cluster, heavy-tailed data).",
    "histogram_concurrent": "The concurrent histogram, written by several threads and read meanwhile, equals the single-writer histogram of the same samples; the library's timing summaries and trace hold their identities, off included.",
    "verdict_rules": "Every rule of the run verdicts fails alone on constructed evidence, the memory and clock series are judged as specified, the same run at another speed gives the same verdicts, and the receiver's accounting agrees with the oracle on seeded fault patterns.",
    "verdict_fixtures": "The verdicts on recorded runs of mdp_peer, including leaking, stalled, corrupting and duplicating ones, and on those runs seen slower or faster, with a clock step, with a series cut short or a limit broken; verify_run.py on files.",
    "verdict_mutations": "Each mutation of a -Dmutations=true build (skip dedup, corrupt a byte after the checksum, leak a buffer per message, stall the drain) is caught by the verdict meant for it and only by plausible others, and the run is ineligible; the same build unmutated, and every scenario, pass.",
    "confirmation_cost": "A confirmation entry of the receiver window (a message received, a message taken by the application) is two nodes of 56 bytes, 64 each in the allocator: the number the bounded-memory verdict explains the memory of the entries with.",
    "off_mode_no_allocation": "Recording a sample or a trace record allocates nothing, and the library's timing sites make exactly the allocations they make with the timing off.",
}


def check_id_docs(mc):
    out = {}
    for cid, (fn, kind) in mc.CHECKS.items():
        out[cid] = ((fn.__doc__ or "").strip().split("\n")[0], kind)
    for cid, test in mc.EXTERNAL.items():
        out[cid] = (EXTERNAL_DOCS[cid] + " Held by the meson test `%s`." % test, "test")
    return out


def build(errors):
    mc = load(CHECKS_PY, "metric_checks")
    checks = check_id_docs(mc)
    meson = open(MESON).read()
    for cid, test in mc.EXTERNAL.items():
        if "test('%s'" % test not in meson:
            errors.append("check %s: meson test %s not registered in tests/meson.build" % (cid, test))
    names = known_names()
    plist = pages()
    for i, (n, f) in enumerate(plist):
        if n != i:
            errors.append("pages must be numbered 00.. without a gap: %s" % f)
    all_ids = set()
    used_checks = set()
    page_rows = []
    metric_rows = []
    texts = {}
    for n, f in plist:
        title, summary, metrics, text = parse(os.path.join(DOCS, f), errors)
        texts[f] = text
        page_rows.append((n, f, title, summary, len(metrics)))
        for m in metrics:
            mid = m["id"]
            if mid in all_ids:
                errors.append("%s: metric %s defined twice" % (f, mid))
            all_ids.add(mid)
            fl = m["fields"]
            for k in FIELDS:
                if k not in fl:
                    errors.append("%s: metric %s has no **%s:**" % (f, mid, k))
            st = fl.get("Status", "")
            if st not in STATUSES:
                errors.append("%s: metric %s: Status must be one of %s, got %r" % (f, mid, ", ".join(STATUSES), st))
            if st in ("partly", "not available") and "Missing" not in fl:
                errors.append("%s: metric %s is %s and needs **Missing:**" % (f, mid, st))
            if st == "available" and "Missing" in fl:
                errors.append("%s: metric %s is available and has **Missing:**" % (f, mid))
            nm = re.findall(r"`([^`]+)`", fl.get("Names", ""))
            if not nm and fl.get("Names", "") != "none":
                errors.append("%s: metric %s: Names must list `names` or say none" % (f, mid))
            if st == "not available" and nm:
                errors.append("%s: metric %s is not available but names %s" % (f, mid, nm))
            for x in nm:
                if x not in names:
                    errors.append("%s: metric %s: unknown name `%s`" % (f, mid, x))
            ck = re.findall(r"`([^`]+)`", fl.get("Check", ""))
            if not ck:
                errors.append("%s: metric %s names no check" % (f, mid))
            for c in ck:
                if c not in checks:
                    errors.append("%s: metric %s: unknown check `%s`" % (f, mid, c))
                used_checks.add(c)
            metric_rows.append((mid, f, m))
    for cid in checks:
        if cid not in used_checks:
            errors.append("check %s is used by no metric" % cid)
    # identifiers in the text
    ids_ok = names | all_ids | set(checks)
    for f, text in texts.items():
        for tok in re.findall(r"`([^`\n]+)`", text):
            if re.fullmatch(r"[a-z][a-z0-9]*(_[a-z0-9]+)+", tok) and tok not in ids_ok:
                errors.append("%s: `%s` is not a counter, field, key, metric or check" % (f, tok))
        for target in re.findall(r"\]\(([^)#\s]+)(?:#[^)]*)?\)", text):
            if "://" in target:
                continue
            path = os.path.normpath(os.path.join(DOCS, target))
            if path != OUT and not os.path.exists(path):
                errors.append("%s: link to %s does not resolve" % (f, target))
    readme = open(os.path.join(ROOT, "docs", "README.md")).read()
    if "metrics/README.md" not in readme:
        errors.append("docs/README.md does not list metrics/README.md")
    return checks, page_rows, metric_rows, used_checks


def cell(s):
    return s.replace("|", "\\|")


def render(checks, page_rows, metric_rows):
    o = []
    o.append("# Metrics catalogue\n")
    o.append("Generated from the pages in this folder by `tools/gen_metrics_index.py`; do not edit.\n")
    o.append("Every metric is defined once, on one page: what it is (a formula), its unit, where it is measured, what")
    o.append("collecting it costs, and the invariant check that fails when the definition is violated. The conventions")
    o.append("all pages share (windows, clocks, notation, the three places a number can come from, what `available`,")
    o.append("`partly` and `not available` mean) are on [00-conventions.md](00-conventions.md).\n")
    o.append("## Pages\n")
    o.append("| # | Page | Metrics | Content |")
    o.append("| --- | --- | --- | --- |")
    for n, f, title, summary, count in page_rows:
        o.append("| %02d | [%s](%s) | %d | %s |" % (n, title, f, count, cell(summary)))
    o.append("\n## Metrics\n")
    o.append("| Metric | Page | Unit | Measured | Status | Check |")
    o.append("| --- | --- | --- | --- | --- | --- |")
    for mid, f, m in metric_rows:
        fl = m["fields"]
        head = " (headline)" if fl.get("Headline", "").startswith("yes") else ""
        o.append("| [`%s`](%s#%s)%s | %s | %s | %s | %s | %s |" % (
            mid, f, mid, head, f[:2], cell(fl.get("Unit", "")), cell(fl.get("Measured", "")),
            fl.get("Status", ""), fl.get("Check", "")))
    o.append("\n## Headline metrics\n")
    o.append("The metrics of the request/response workload (4 KiB requests, many open at once):\n")
    for mid, f, m in metric_rows:
        if m["fields"].get("Headline", "").startswith("yes"):
            o.append("- [`%s`](%s#%s): %s" % (mid, f, mid, m["fields"].get("Status", "")))
    o.append("\n## Not available\n")
    o.append("Defined, not exported yet (the library or `mdp_peer` has no counter for it, or no collector exists):\n")
    for mid, f, m in metric_rows:
        fl = m["fields"]
        if fl.get("Status") != "available":
            o.append("- `%s` (%s): %s" % (mid, fl.get("Status"), fl.get("Missing", "")))
    o.append("\n## Invariant checks\n")
    o.append("The checks live in `tests/metrics/` and run in the test suite: `metrics_runs` applies each to fresh")
    o.append("loopback runs of `mdp_peer`, `metrics_selftest` breaks a counter of a recorded run in the way a defect")
    o.append("would and demands that the check notices, `metrics_histogram` holds the percentile estimate against an")
    o.append("exact reference, `timing` and `timing_alloc` hold the library's timing. A check marked *predicate* is a function of numbers for a metric that is not exported yet;")
    o.append("the self-test gives it an example that satisfies the definition and one that violates it.\n")
    o.append("| Check | Holds | Kind | Metrics |")
    o.append("| --- | --- | --- | --- |")
    users = {}
    for mid, f, m in metric_rows:
        for c in re.findall(r"`([^`]+)`", m["fields"].get("Check", "")):
            users.setdefault(c, []).append(mid)
    for cid in sorted(checks):
        doc, kind = checks[cid]
        o.append("| `%s` | %s | %s | %s |" % (cid, cell(doc), "predicate" if kind == "predicate" else kind,
                                             ", ".join("`%s`" % x for x in users.get(cid, []))))
    return "\n".join(o) + "\n"


def main():
    errors = []
    checks, page_rows, metric_rows, _ = build(errors)
    text = render(checks, page_rows, metric_rows)
    for e in errors:
        print("gen_metrics_index: " + e, file=sys.stderr)
    if "--check" in sys.argv[1:]:
        current = open(OUT).read() if os.path.exists(OUT) else ""
        if current != text:
            print("gen_metrics_index: %s is out of date; run tools/gen_metrics_index.py" % OUT, file=sys.stderr)
            return 1
        return 1 if errors else 0
    if errors:
        return 1
    with open(OUT, "w") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
