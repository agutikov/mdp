#!/usr/bin/env python3
"""run_peer_tests.py MDP_PEER PEER_SCHEMA STATS_SCHEMA [--only NAME]

Runs mdp_peer processes on loopback and checks what they report: the scenario
table (1:1 uni, 1:1 bi, 1:1 reqresp, 4:1, 1:4, 2:2), faults, the size classes of
both profiles, pacing, seeds, corrupted payloads with and without a checksum,
affinity, and the command line errors. Every run's JSON summary is checked
against the generated schema, its embedded statistics and the CSV time series
against the statistics schema (conservation of the packet classes), and the
one-row summary CSV against the JSON.
"""
import csv
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import check_stats_output  # noqa: E402
import verify_run  # noqa: E402

sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "collect"))
import fingerprint  # noqa: E402
import run_record  # noqa: E402
import validate_run  # noqa: E402

PEER, PEER_SCHEMA_PATH, STATS_SCHEMA_PATH = sys.argv[1:4]
ONLY = sys.argv[5] if len(sys.argv) > 5 and sys.argv[4] == "--only" else None
PEER_SCHEMA = json.load(open(PEER_SCHEMA_PATH))
STATS_SCHEMA = json.load(open(STATS_SCHEMA_PATH))
WORK = tempfile.mkdtemp(prefix="mdp_peer_test_")
LOCAL = "127.0.0.1"
# A sanitizer build holds freed memory back (ASan's quarantine) and keeps shadow memory: its resident memory grows with the
# messages handled, which is not a leak. The memory verdict of a long run there gets a slack that says so.
SANITIZED = any(("/%s/" % d) in os.path.abspath(PEER) for d in ("asan", "tsan"))
COMMON = ["--log-level", "warn", "--stats-interval", "20ms", "--linger", "150ms", "--drain-timeout", "20s"]
FAST = "packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60"
failures = []
counter = [0]
created = []  # the peers of the scenario that is running
RUN_SCHEMA = json.load(open(os.path.join(HERE, "..", "..", "docs", "run-schema.json")))
# the scenario table: every one of these is a clean run, eligible for goodput claims
TABLE = ("uni_1_1", "bi_1_1", "reqresp_1_1", "many_to_one", "one_to_many", "two_to_two")
fingerprint_once = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("  FAILED: " + what)


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((LOCAL, 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Peer:
    """One mdp_peer process; waits for its first output line (the context is up)."""

    def __init__(self, name, args, listen=None):
        counter[0] += 1
        self.base = os.path.join(WORK, "%03d_%s" % (counter[0], name))
        self.json, self.csv, self.scsv = self.base + ".json", self.base + ".csv", self.base + ".summary.csv"
        self.verdicts = self.base + ".verdicts.json"
        listen = "%s:0" % LOCAL if listen is None else listen  # "": no --listen
        self.args = [PEER] + (["--listen", listen] if listen else []) + ["--json", self.json, "--csv", self.csv, "--summary-csv", self.scsv, "--verdicts", self.verdicts] + COMMON + args
        self.p = subprocess.Popen(self.args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        created.append(self)
        # log lines may come before the listening line (e.g. a socket buffer the kernel capped)
        early = ""
        line = self.p.stdout.readline()
        while line.startswith("[") and "listening on" not in line:
            early += line
            line = self.p.stdout.readline()
        m = re.search(r"listening on (\S+):(\d+)", line)
        self.port = int(m.group(2)) if m else None
        self.first = line
        self.summary = None
        self.out = early

    def dest(self):
        return "%s:%d" % (LOCAL, self.port)

    def wait(self, timeout=90):
        try:
            out, _ = self.p.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            self.p.kill()
            out, _ = self.p.communicate()
            check(False, "%s timed out" % self.base)
        self.out = self.out + self.first + (out or "")
        self.rc = self.p.returncode
        if os.path.exists(self.json):
            self.summary = json.load(open(self.json))
        return self


def run_peer(name, args, **kw):
    p = Peer(name, args, **kw)
    return p.wait()


def validate(p, label):
    """Schema, statistics conservation, CSV."""
    s = p.summary
    if s is None:
        check(False, "%s: no summary written (exit %s)\n%s" % (label, getattr(p, "rc", "?"), p.out[-2000:]))
        return
    errors = []
    check_stats_output.check(s, PEER_SCHEMA, PEER_SCHEMA, "$", errors)
    errors += check_stats_output.check_stats(STATS_SCHEMA, s["stats"], p.csv, exact_rows=False)
    for e in errors:
        check(False, "%s: %s" % (label, e))
    # the one-row CSV carries the flat fields of the JSON
    with open(p.scsv, newline="") as f:
        rows = list(csv.reader(f))
    check(rows[0] == PEER_SCHEMA["x-csv-columns"], "%s: summary CSV header" % label)
    row = dict(zip(rows[0], rows[1]))
    for k in PEER_SCHEMA["x-csv-columns"]:
        v = s[k]
        text = ("true" if v else "false") if isinstance(v, bool) else str(v)
        # a double is written with 9 significant digits in the CSV (scientific from 1e9 on) and
        # with its shortest form in the JSON, which reads back as an int when it has no fraction
        if isinstance(v, float) or (not isinstance(v, str) and re.fullmatch(r"-?\d+(\.\d+)?[eE][+-]?\d+", row[k])):
            check(abs(float(row[k]) - v) <= 1e-8 * max(1, abs(v)), "%s: summary CSV %s: %r vs %r" % (label, k, row[k], text))
        else:
            check(row[k] == text, "%s: summary CSV %s: %r vs %r" % (label, k, row[k], text))
    st = s["stats"]["counters"]
    # what the application saw matches what the library says (receivers)
    check(st["messages_delivered"] >= s["rx_verified"], "%s: delivered below verified" % label)
    check(s["schema"] == PEER_SCHEMA["x-schema-version"], "%s: schema version" % label)
    # the verdicts: valid against their schema, the same as the rules say (mdp_peer --evaluate), the same as the summary says
    if os.path.exists(p.verdicts):
        report, ok = verify_run.check_run([p.verdicts], PEER, [p.json])
        for e in report["errors"]:
            check(False, "%s: verdicts: %s" % (label, e))
    else:
        check(False, "%s: no verdict document written" % label)


def clean(p, label):
    validate(p, label)
    check(p.rc == 0, "%s: exit status %s: %s" % (label, p.rc, p.summary and p.summary["failure"]))
    if p.summary:
        s = p.summary
        check(s["drain_completed"], "%s: drain" % label)
        doc = json.load(open(p.verdicts))
        check(doc["eligible"] and not doc["failed"], "%s: verdicts %s" % (label, doc["failed"] or doc["unavailable"]))
        check(s["rx_mismatches"] == 0 and s["rx_duplicates"] == 0 and s["rx_missing"] == 0, "%s: verification" % label)
        check(s["tx_timed_out"] == 0, "%s: timeouts" % label)


def receiver(name, expect, extra=None):
    return Peer(name, ["--expect-sources", str(expect), "--duration", "60s"] + (extra or []))


def scenario(fn):
    fn.is_scenario = True
    return fn


def heavy(fn):
    """A scenario that runs only by name (--only NAME): the heavy suite."""
    fn.is_scenario = True
    fn.is_heavy = True
    return fn


@scenario
def uni_1_1():
    r = receiver("uni_r", 1)
    s = run_peer("uni_s", ["--dest", r.dest(), "--count", "400", "--size", "64,1KiB,1400", "--seed", "5"])
    r.wait()
    clean(s, "uni sender")
    clean(r, "uni receiver")
    S, R = s.summary, r.summary
    check(S["tx_messages"] == 400 and S["tx_confirmed"] == 400, "uni: sender counts")
    check(R["rx_verified"] == 400, "uni: receiver verified")
    check(R["rx_sources"] == 1 and R["rx_sources_ended"] == 1, "uni: sources")
    src = R["sources"][0]
    check(src["src"] == S["source_id"] and src["received"] == 400 and src["announced"] == 400 and src["ended"], "uni: source row")
    check(src["digest"] == R["delivered_digest"], "uni: digest")
    check(R["primary_label"] == "goodput" and S["primary_label"] == "wire rate", "uni: labels")
    check(R["rate_source"] == "rx_verified" and S["rate_source"] == "tx_confirmed", "uni: rate source")
    check(R["verification_clean"], "uni: clean")
    check(R["oneway_count"] == 400 and S["confirm_count"] == 400, "uni: latency samples")


@scenario
def bi_1_1():
    pa, pb = free_port(), free_port()
    a = Peer("bi_a", ["--pattern", "bi", "--dest", "%s:%d" % (LOCAL, pb), "--count", "300", "--expect-sources", "1"], listen="%s:%d" % (LOCAL, pa))
    b = Peer("bi_b", ["--pattern", "bi", "--dest", "%s:%d" % (LOCAL, pa), "--count", "300", "--expect-sources", "1"], listen="%s:%d" % (LOCAL, pb))
    a.wait()
    b.wait()
    for p, n in ((a, "a"), (b, "b")):
        clean(p, "bi " + n)
        if p.summary:
            check(p.summary["tx_messages"] == 300 and p.summary["rx_verified"] == 300, "bi %s: counts" % n)
            check(p.summary["role"] == "both" and p.summary["pattern"] == "bi", "bi %s: role" % n)


@scenario
def reqresp_1_1():
    r = receiver("rr_r", 1, ["--pattern", "reqresp"])
    s = run_peer("rr_s", ["--pattern", "reqresp", "--dest", r.dest(), "--count", "300", "--size", "100-3000", "--outstanding", "8"])
    r.wait()
    clean(s, "reqresp requester")
    clean(r, "reqresp responder")
    S, R = s.summary, r.summary
    check(S["requests_sent"] == 300 and S["responses_received"] == 300, "reqresp: requester counts")
    check(S["rtt_count"] == 300 and S["rtt_us_p50"] > 0 and S["rtt_us_p99"] >= S["rtt_us_p50"], "reqresp: rtt")
    check(S["requests_timed_out"] == 0 and S["late_responses"] == 0, "reqresp: no late")
    check(R["responses_sent"] == 300 and R["rx_verified"] == 300, "reqresp: responder counts")
    check(S["rx_verified"] == 300 and {x["stream"] for x in S["sources"]} == {"response"}, "reqresp: responses are their own stream")


@scenario
def answer_size():
    # The read form (small request, 4 KiB answer) and the write form (4 KiB request, small answer): the answer size is a flag of
    # the responder, the answers carry the test header and are verified like every message, in both directions.
    for form, req, ans in (("read", 64, 4096), ("write", 4096, 64)):
        r = receiver("as_r_" + form, 1, ["--pattern", "reqresp", "--answer-size", str(ans)])
        s = run_peer("as_s_" + form, ["--pattern", "reqresp", "--dest", r.dest(), "--count", "200", "--size", str(req), "--outstanding", "16"])
        r.wait()
        clean(s, form + " requester")
        clean(r, form + " responder")
        S, R = s.summary, r.summary
        check(S["requests_sent"] == 200 and S["responses_received"] == 200, form + ": request counts")
        check(R["responses_sent"] == 200, form + ": responder counts")
        check(R["rx_verified_bytes"] == 200 * req, form + ": responder verified the requests")
        check(S["rx_verified_bytes"] == 200 * ans and S["rx_verified"] == 200, form + ": requester verified the answers")
        check(S["rx_mismatches"] == 0 and R["rx_mismatches"] == 0 and S["verification_clean"] and R["verification_clean"], form + ": both directions clean")
    # a mix of answer sizes follows the responder's seed
    r = receiver("as_r_mix", 1, ["--pattern", "reqresp", "--answer-size", "64:50,1KiB:50", "--seed", "3"])
    s = run_peer("as_s_mix", ["--pattern", "reqresp", "--dest", r.dest(), "--count", "200", "--size", "100", "--outstanding", "8"])
    r.wait()
    clean(s, "mixed answers requester")
    clean(r, "mixed answers responder")
    check(64 * 200 < s.summary["rx_verified_bytes"] < 1024 * 200, "mixed answers: both sizes were used")


@scenario
def many_to_one():
    r = receiver("n1_r", 4)
    senders = [Peer("n1_s%d" % i, ["--dest", r.dest(), "--count", "100", "--id", str(11 + i)]) for i in range(4)]
    for s in senders:
        s.wait()
        clean(s, "4:1 sender")
    r.wait()
    clean(r, "4:1 receiver")
    R = r.summary
    check(R["rx_verified"] == 400 and R["rx_sources"] == 4 and R["rx_sources_ended"] == 4, "4:1: receiver counts")
    check(sorted(x["src"] for x in R["sources"]) == [11, 12, 13, 14] and all(x["received"] == 100 for x in R["sources"]), "4:1: per source")


@scenario
def one_to_many():
    rs = [receiver("1n_r%d" % i, 1) for i in range(4)]
    weights = [1, 1, 2, 4]
    args = []
    for r, w in zip(rs, weights):
        args += ["--dest", "%s@%d" % (r.dest(), w)]
    s = run_peer("1n_s", args + ["--count", "800"])
    clean(s, "1:4 sender")
    for r, w in zip(rs, weights):
        r.wait()
        clean(r, "1:4 receiver")
        check(r.summary["rx_verified"] == 100 * w, "1:4: weight %d got %s" % (w, r.summary["rx_verified"]))
    check(s.summary["tx_messages"] == 800 and s.summary["destinations"].count("@") == 4, "1:4: sender")


@scenario
def two_to_two():
    rs = [receiver("22_r%d" % i, 2) for i in range(2)]
    ss = [Peer("22_s%d" % i, ["--dest", rs[0].dest(), "--dest", rs[1].dest(), "--count", "200", "--id", str(21 + i)]) for i in range(2)]
    for s in ss:
        s.wait()
        clean(s, "2:2 sender")
    for r in rs:
        r.wait()
        clean(r, "2:2 receiver")
        check(r.summary["rx_verified"] == 200 and r.summary["rx_sources"] == 2, "2:2: receiver counts")
        check(all(x["received"] == 100 for x in r.summary["sources"]), "2:2: per source")


@scenario
def faults():
    cfg = ["--config", FAST, "--drop-rate", "0.1", "--dup-rate", "0.1", "--reorder-rate", "0.1", "--seed", "3"]
    r = receiver("f_r", 1, cfg + ["--linger", "600ms"])
    s = run_peer("f_s", cfg + ["--dest", r.dest(), "--count", "500", "--size", "64-3000", "--linger", "600ms"])
    r.wait()
    clean(s, "faults sender")
    clean(r, "faults receiver")
    check(r.summary["rx_verified"] == 500 and r.summary["rx_duplicates"] == 0, "faults: all delivered once")
    cs, cr = s.summary["stats"]["counters"], r.summary["stats"]["counters"]
    check(cs["filter_tx_dropped"] > 0 and cs["filter_duplicated"] > 0 and cs["filter_delayed"] > 0, "faults: the filter acted")
    check(cs["retransmissions_data"] > 0 or cs["blocks_retransmitted"] > 0, "faults: data was retransmitted")
    check(cr["duplicates_dropped"] + cr["blocks_duplicate"] > 0, "faults: the receiver dropped duplicates")


@scenario
def retransmitted_share_with_filter():
    """A sender whose own filter drops a tenth of its datagrams reports the retransmitted share the library counted before the
    filter (the run of the former witness: the share read a seventieth of the real one)."""
    cfg = ["--config", FAST]
    r = receiver("rs_r", 1, cfg)
    s = run_peer("rs_s", cfg + ["--dest", r.dest(), "--size", "1MiB", "--count", "10", "--drop-rate", "0.10", "--seed", "3"])
    r.wait()
    clean(s, "share sender")
    clean(r, "share receiver")
    c, share = s.summary["stats"]["counters"], s.summary["retransmitted_bytes_share"]
    check(c["filter_tx_dropped"] > 0 and c["blocks_retransmitted"] > 0, "share: the filter dropped and blocks were retransmitted")
    check(abs(share - c["tx_decided_retransmission_bytes"] / c["tx_decided_bytes"]) <= 1e-9 * max(1, share),
          "share: %r is not the library's retransmitted bytes over the bytes decided" % share)
    blocks = 10 * 1024  # first transmissions of 10 messages of 1 MiB at 1024 payload bytes per block
    real = c["blocks_retransmitted"] / (blocks + c["blocks_retransmitted"])
    check(share > real / 2, "share: %r below half of the retransmitted block share %r" % (share, real))


@scenario
def responder_cpu_per_message():
    """cpu_ns_per_msg divides the CPU of the window by the messages sent, the responses sent and the messages received, at the
    responder as at the requester (the run of the former witness: the responder left its responses out and read twice the value).
    The window is a part of the life of the process, so the figure times the messages handled cannot exceed the process CPU."""
    r = receiver("cp_r", 1, ["--pattern", "reqresp"])
    s = run_peer("cp_s", ["--pattern", "reqresp", "--dest", r.dest(), "--count", "2000", "--size", "4KiB", "--outstanding", "16"])
    r.wait()
    clean(s, "cpu requester")
    clean(r, "cpu responder")
    check(r.summary["responses_sent"] == 2000 and s.summary["responses_received"] == 2000, "cpu: the requests were answered")
    for who, p in (("requester", s), ("responder", r)):
        m = p.summary
        handled = m["tx_messages"] + m["responses_sent"] + m["rx_messages"]
        check(handled >= 4000, "cpu %s: %d messages handled" % (who, handled))
        total_ns = (m["cpu_user_s"] + m["cpu_system_s"]) * 1e9
        share = m["cpu_ns_per_msg"] * handled / total_ns
        check(0.3 <= share <= 1.02, "cpu %s: cpu_ns_per_msg x messages handled is %.2f of the process CPU" % (who, share))
        check(abs(m["cpu_ns_per_msg"] / m["cpu_ns_per_byte"] - 4096) <= 0.02 * 4096, "cpu %s: bytes per message" % who)


@scenario
def scripted_faults():
    """A scripted burst and a duplicate every 5th datagram: deterministic counts, delivered once each, the request recovery
    reported with a scripted fault in a request/response run."""
    cfg = ["--config", FAST + ",recovery_histograms=true", "--script", "drop@10x3", "--script", "dup@5/5"]
    r = receiver("sf_r", 1, ["--config", FAST])
    s = run_peer("sf_s", cfg + ["--dest", r.dest(), "--count", "100", "--size", "64"])
    r.wait()
    clean(s, "script sender")
    clean(r, "script receiver")
    c, rec = s.summary["stats"]["counters"], s.summary["stats"]["recovery"]
    check(c["filter_tx_dropped"] >= 3, "script: the burst was dropped (%d)" % c["filter_tx_dropped"])
    check(c["tx_decided_retransmission_packets"] >= 3 and rec["retry_count"]["sum"] == c["tx_decided_retransmission_packets"],
          "script: retries are the retransmissions")
    check(c["filter_duplicated"] >= 15, "script: copies were made (%d)" % c["filter_duplicated"])
    check(not s.summary["request_recovery_known"], "script: no request recovery without requests")
    r = receiver("sr_r", 1, ["--config", FAST])
    s = run_peer("sr_s", ["--config", FAST, "--script", "drop@10x3", "--pattern", "reqresp", "--dest", r.dest(), "--count", "60",
                          "--size", "64", "--outstanding", "4"])
    r.wait()
    clean(s, "request script sender")
    check(s.summary["request_recovery_known"] and s.summary["request_recovery_ms"] >= 0, "script: request recovery is measured")


# The loss matrix at the peer: seeds x fault patterns. Every unmutated run must pass every verdict, both ends together
# (verify_run), and deliver the same set whatever the faults did.
MATRIX_PATTERNS = {
    "drop": ["--drop-rate", "0.1"],
    "dup": ["--dup-rate", "0.2"],
    "reorder": ["--reorder-rate", "0.2"],
    "all": ["--drop-rate", "0.05", "--dup-rate", "0.1", "--reorder-rate", "0.1"],
    "corrupt": ["--corrupt-rate", "0.1", "--corrupt-min-size", "1044"],
}


def loss_matrix_cell(seed, pattern, count, size):
    cfg = "checksum=crc32c," + FAST if pattern == "corrupt" else FAST
    r = receiver("lm_r", 1, ["--config", cfg])
    s = run_peer("lm_s", ["--config", cfg, "--dest", r.dest(), "--count", str(count), "--size", size, "--seed", str(seed), "--id", "5"] + MATRIX_PATTERNS[pattern])
    r.wait()
    label = "loss matrix seed %d %s" % (seed, pattern)
    clean(s, label + " sender")
    clean(r, label + " receiver")
    report, ok = verify_run.check_run([s.verdicts, r.verdicts], PEER, [s.json, r.json])
    check(ok and report["eligible"], "%s: the run is not eligible: %s %s" % (label, report["verdicts"], report["errors"]))
    return r.summary["delivered_digest"]


@scenario
def loss_matrix():
    for seed in (1, 2, 3):
        digests = {loss_matrix_cell(seed, pattern, 300, "64-3000") for pattern in MATRIX_PATTERNS}
        check(len(digests) == 1, "loss matrix seed %d: faults changed the delivered set: %s" % (seed, digests))


@heavy
def loss_matrix_heavy():
    for seed in range(1, 13):
        digests = {loss_matrix_cell(seed, pattern, 3000, "64-8000") for pattern in MATRIX_PATTERNS}
        check(len(digests) == 1, "loss matrix seed %d: faults changed the delivered set: %s" % (seed, digests))


@heavy
def oneway_flood_memory():
    """A one-way flood of 64-byte messages, unpaced, long enough for the confirmation entries of the receiver to reach
    their plateau (they follow the rate of the sender for a few seconds, see the bounded-memory verdict): the receiver's
    memory verdict passes, the run is eligible. By count of messages, not time; heavy because the flood takes seconds."""
    r = receiver("flood_r", 1)
    s = run_peer("flood_s", ["--dest", r.dest(), "--count", "3000000", "--size", "64", "--seed", "1"])
    r.wait()
    clean(s, "flood sender")
    clean(r, "flood receiver")
    doc = json.load(open(r.verdicts))
    check(doc["verdicts"]["bounded_memory"]["status"] == "pass", "flood: bounded_memory %s" % doc["verdicts"]["bounded_memory"])
    check(r.summary["rx_verified"] == 3000000, "flood: every message verified")


@scenario
def seeds():
    digests = []
    for seed, extra in (("7", []), ("7", []), ("8", []), ("7", ["--drop-rate", "0.05", "--config", FAST]), ("7", ["--drop-rate", "0.05", "--config", FAST])):
        r = receiver("seed_r", 1, extra + ["--linger", "400ms"])
        s = run_peer("seed_s", extra + ["--dest", r.dest(), "--count", "300", "--size", "64-4000", "--seed", seed, "--id", "5", "--linger", "400ms"])
        r.wait()
        clean(s, "seed sender")
        clean(r, "seed receiver")
        digests.append((r.summary["delivered_digest"], s.summary["tx_payload_bytes"]))
    check(digests[0] == digests[1], "seed: the same seed delivers the same set")
    check(digests[0][0] != digests[2][0], "seed: another seed delivers another set")
    check(digests[3] == digests[4], "seed: the same seed and faults deliver the same set")
    check(digests[3] == digests[0], "seed: faults do not change the delivered set")


def size_run(name, profile, size, count, unit, metric):
    r = receiver(name + "_r", 1, ["--profile", profile])
    s = run_peer(name + "_s", ["--profile", profile, "--dest", r.dest(), "--count", str(count), "--size", size])
    r.wait()
    clean(s, name + " sender")
    clean(r, name + " receiver")
    for who, p in (("sender", s), ("receiver", r)):
        P = p.summary
        check(P["profile"] == profile and P["primary_metric"] == metric and P["primary_unit"] == unit, "%s %s: primary metric" % (name, who))
        want = P["msgs_per_s"] if profile == "iops" else P["payload_gbytes_per_s"]
        check(P["primary_value"] == want and want > 0, "%s %s: primary value %s" % (name, who, P["primary_value"]))
        # the other class's numbers are there too
        check(P["msgs_per_s"] > 0 and P["payload_gbytes_per_s"] > 0 and P["payload_gbit_per_s"] > 0, "%s %s: both classes reported" % (name, who))
        check(abs(P["payload_gbit_per_s"] - 8 * P["payload_gbytes_per_s"]) < 1e-6 * max(1, P["payload_gbit_per_s"]), "%s %s: Gbit/s" % (name, who))
        check(P["cpu_ns_per_msg"] > 0 and P["cpu_ns_per_byte"] > 0 and P["cpu_user_s"] + P["cpu_system_s"] > 0, "%s %s: cpu" % (name, who))
    R = r.summary
    check(R["primary_label"] == "goodput" and R["rate_source"] == "rx_verified", "%s: goodput label" % name)
    check(R["rx_verified"] == count and R["rx_verified_bytes"] == count * int(re.sub(r"\D", "", size)) * {"": 1, "KiB": 1024, "MiB": 1048576}[re.sub(r"\d", "", size)], "%s: bytes" % name)
    check(R["oneway_count"] == count and s.summary["confirm_count"] == count, "%s: completion time samples" % name)
    check(0 <= s.summary["retransmitted_bytes_share"] < 0.5, "%s: retransmitted share" % name)
    check(R["reassembly_bytes_peak"] >= 0, "%s: reassembly memory" % name)


@scenario
def sizes_iops():
    size_run("iops64", "iops", "64", 3000, "msg/s", "messages_per_s")
    size_run("iops1k", "iops", "1KiB", 3000, "msg/s", "messages_per_s")


@scenario
def sizes_bulk():
    size_run("bulk1m", "bulk", "1MiB", 8, "GB/s", "payload_gbytes_per_s")
    size_run("bulk4m", "bulk", "4MiB", 4, "GB/s", "payload_gbytes_per_s")


@scenario
def weighted_mix():
    r = receiver("mix_r", 1)
    s = run_peer("mix_s", ["--dest", r.dest(), "--count", "1000", "--size", "64:90,1KiB:10", "--seed", "2"])
    r.wait()
    clean(r, "mix receiver")
    mean = r.summary["rx_verified_bytes"] / 1000
    check(130 <= mean <= 190, "mix: mean size %s (expected about 160)" % mean)
    check(s.summary["size_spec"] == "64:90,1KiB:10", "mix: spec echoed")


@scenario
def pacing():
    for rate, extra in (("1000msg/s", []), ("800kbps", ["--size", "100"]), ("50%", ["--reference", "2000msg/s"])):
        r = receiver("rate_r", 1)
        s = run_peer("rate_s", ["--dest", r.dest(), "--rate", rate, "--duration", "500ms"] + extra)
        r.wait()
        clean(s, "rate %s sender" % rate)
        clean(r, "rate %s receiver" % rate)
        S = s.summary
        check(S["mode"] == "open_loop", "rate %s: open loop" % rate)
        check(400 <= S["tx_messages"] <= 500, "rate %s: %s messages in 0.5 s (expected 500)" % (rate, S["tx_messages"]))
        check(S["window_basis"] == "duration" and 0.4 <= S["window_s"] <= 0.7, "rate %s: window %s" % (rate, S["window_s"]))
        check(S["schedule_lag_max_us"] >= 0 and S["late_sends"] <= S["tx_messages"], "rate %s: lag fields" % rate)
    c = run_peer("closed", ["--dest", "%s:9" % LOCAL, "--count", "1", "--drain-timeout", "300ms", "--config", "retransmission_retry_limit=1,packet_retransmission_timeout=20ms"])
    check(c.rc == 1 and c.summary and not c.summary["drain_completed"] or (c.summary and c.summary["tx_timed_out"] > 0), "no receiver: the run fails")
    validate(c, "no receiver")
    doc = json.load(open(c.verdicts))
    check(not doc["eligible"] and doc["failed"], "no receiver: a verdict failed: %s" % doc["failed"])


@scenario
def warmup():
    r = receiver("warm_r", 1)
    s = run_peer("warm_s", ["--dest", r.dest(), "--duration", "1s", "--warmup", "500ms", "--rate", "1000msg/s"])
    r.wait()
    clean(s, "warmup sender")
    check(0.35 <= s.summary["window_s"] <= 0.7 and 0.45 <= s.summary["warmup_s"] <= 0.7, "warmup: window %s warmup %s" % (s.summary["window_s"], s.summary["warmup_s"]))


@scenario
def verdicts_pair():
    verify = os.path.join(HERE, "..", "..", "tools", "verify_run.py")

    def run_verify(*paths):
        return subprocess.run([sys.executable, verify, "--peer", PEER] + list(paths), capture_output=True, text=True)

    # a clean pair: both documents valid, as the rules say and as the summaries say; the run is eligible
    r = receiver("v_r", 1)
    s = run_peer("v_s", ["--dest", r.dest(), "--count", "300", "--size", "512"])
    r.wait()
    clean(s, "verdicts sender")
    clean(r, "verdicts receiver")
    out = run_verify(s.verdicts, r.verdicts)
    check(out.returncode == 0 and "run ELIGIBLE" in out.stdout, "verify_run: clean pair eligible: %s %s" % (out.returncode, out.stdout[-300:]))
    # verification off: nothing was checked, the exit status is 0 and the run makes no goodput claim
    r = receiver("v_nr", 1, ["--no-verify"])
    s = run_peer("v_ns", ["--dest", r.dest(), "--count", "300", "--size", "512", "--no-verify"])
    r.wait()
    validate(r, "unverified receiver")
    validate(s, "unverified sender")
    doc = json.load(open(r.verdicts))
    check(r.rc == 0 and s.rc == 0, "unverified: exit status 0")
    check(doc["verdicts"]["integrity"]["status"] == "unavailable" and not doc["eligible"], "unverified: integrity unavailable, not eligible")
    check(r.summary["primary_label"] == "wire rate", "unverified: wire rate")
    out = run_verify(s.verdicts, r.verdicts)
    check(out.returncode == 1 and "INELIGIBLE" in out.stdout, "verify_run: unverified pair not eligible: %s" % out.returncode)
    # a document that was edited does not match the rules: the check itself fails (2), it does not pass the run
    r = receiver("v_er", 1)
    s = run_peer("v_es", ["--dest", r.dest(), "--count", "300", "--size", "512"])
    r.wait()
    doc = json.load(open(r.verdicts))
    doc["verdicts"]["integrity"] = {"status": "fail", "detail": "edited"}
    doc["failed"] = ["integrity"]
    edited = r.verdicts + ".edited"
    json.dump(doc, open(edited, "w"))
    out = run_verify(s.verdicts, edited)
    check(out.returncode == 2 and "rules say otherwise" in out.stdout, "verify_run: an edited verdict is refused: %s %s" % (out.returncode, out.stdout[-300:]))
    # a series long enough for the memory verdict: one sample per 1024 messages
    slack = ["--rss-slack", "1GiB"] if SANITIZED else []
    r = receiver("v_lr", 1, slack)
    s = run_peer("v_ls", ["--dest", r.dest(), "--count", "20000", "--size", "256", "--outstanding", "256"] + slack)
    r.wait()
    clean(s, "long sender")
    clean(r, "long receiver")
    for p in (s, r):
        doc = json.load(open(p.verdicts))
        check(doc["verdicts"]["bounded_memory"]["status"] == "pass", "long run: bounded_memory %s" % doc["verdicts"]["bounded_memory"])
        check(doc["verdicts"]["clock_sane"]["status"] == "pass", "long run: clock_sane")
        check(len(doc["evidence"]["series"]) >= 20000 // 1024, "long run: one sample per 1024 messages: %d" % len(doc["evidence"]["series"]))
        want = 1 << 30 if SANITIZED else 16 * 1024 * 1024 + 4 * doc["evidence"]["message_bytes_max"]
        check(doc["evidence"]["rss_slack_bytes"] == want, "long run: memory slack %d" % doc["evidence"]["rss_slack_bytes"])
        check(doc["evidence"]["clock_step_limit_ns"] == 50_000_000, "long run: default clock step limit")


@scenario
def sizes():
    """Every key that sizes an instance or bounds a round at the smallest and at the largest value of its range, on both
    peers: with faults the same messages arrive once each and are confirmed, and a longer clean run passes every
    verdict, the memory of the largest slot arrays included. At the smallest a datagram goes per system call and round
    and nothing backs off: slow, so the retry limit is far above what a lossy run needs."""
    keys = ("receive_slots", "send_slots", "max_data_datagrams_per_peer", "max_confirmation_datagrams_per_peer",
            "max_closing_datagrams_per_peer", "max_rx_held_datagrams", "max_backoff_doublings")
    ends = {"smallest": (1, 1, 1, 1, 1, 1, 0), "largest": (65536, 65536, 65536, 65536, 65536, 16777216, 16)}
    for name, values in ends.items():
        sizes = ",".join("%s=%d" % kv for kv in zip(keys, values))
        cfg = ["--config", "packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=2000," + sizes]
        faulty = cfg + ["--drop-rate", "0.05", "--dup-rate", "0.05", "--reorder-rate", "0.05", "--seed", "3", "--linger", "600ms"]
        r = receiver("sz_f_r_" + name, 1, faulty)
        s = run_peer("sz_f_s_" + name, faulty + ["--dest", r.dest(), "--count", "500", "--size", "64-3000"])
        r.wait()
        clean(s, "%s sizes with faults, sender" % name)
        clean(r, "%s sizes with faults, receiver" % name)
        check(r.summary and r.summary["rx_verified"] == 500, "%s sizes with faults: all delivered once" % name)
        slack = ["--rss-slack", "1GiB"] if SANITIZED else []
        r = receiver("sz_l_r_" + name, 1, cfg + slack)
        s = run_peer("sz_l_s_" + name, cfg + slack + ["--dest", r.dest(), "--count", "20000", "--size", "256", "--outstanding", "256"])
        r.wait()
        for p, who in ((s, "sender"), (r, "receiver")):
            clean(p, "%s sizes, long %s" % (name, who))
            doc = json.load(open(p.verdicts))
            check(doc["verdicts"]["bounded_memory"]["status"] == "pass",
                  "%s sizes, long %s: bounded_memory %s" % (name, who, doc["verdicts"]["bounded_memory"]))
            used = dict(kv.split("=", 1) for kv in p.summary["library_config"].split(";"))
            check(all(used.get(k) == str(v) for k, v in zip(keys, values)), "%s sizes, %s: the keys in the summary" % (name, who))


@scenario
def corruption():
    # 1024-byte messages (a full block): one datagram each, 1044 bytes, longer than any confirmation of 60 messages.
    base = ["--size", "1024", "--count", "60", "--seed", "3", "--corrupt-rate", "0.3", "--corrupt-min-size", "1044"]
    # checksum off (the default): the damaged payload reaches the application and verification finds it
    r = receiver("c_off_r", 1, ["--config", FAST])
    s = run_peer("c_off_s", base + ["--dest", r.dest(), "--config", "checksum=off," + FAST])
    r.wait()
    validate(r, "corrupt off receiver")
    validate(s, "corrupt off sender")
    R = r.summary
    check(s.summary["stats"]["counters"]["filter_corrupted"] > 0, "corrupt off: the filter corrupted datagrams")
    check(R["rx_mismatches"] > 0 and R["rx_mismatch_checksum"] > 0, "corrupt off: verification detected %s" % R["rx_mismatches"])
    check(R["stats"]["counters"]["malformed_checksum"] == 0, "corrupt off: the library did not drop them")
    check(r.rc == 1 and not R["verification_clean"] and "failed verification" in R["failure"], "corrupt off: exit status and reason")
    doc = json.load(open(r.verdicts))
    check("integrity" in doc["failed"] and not doc["eligible"], "corrupt off: the integrity verdict failed and the run is ineligible: %s" % doc["failed"])
    check(set(doc["failed"]) <= {"integrity", "unique_delivery"}, "corrupt off: only integrity and unique_delivery: %s" % doc["failed"])
    check(R["rx_verified"] + R["rx_mismatches"] == 60, "corrupt off: every message arrived once, some damaged")
    # crc32c: the damaged datagram is dropped by the library and sent again
    CRC = "checksum=crc32c," + FAST
    r = receiver("c_crc_r", 1, ["--config", CRC])
    s = run_peer("c_crc_s", base + ["--dest", r.dest(), "--config", CRC])
    r.wait()
    clean(s, "corrupt crc sender")
    clean(r, "corrupt crc receiver")
    R, S = r.summary, s.summary
    check(S["stats"]["counters"]["filter_corrupted"] > 0, "corrupt crc: the filter corrupted datagrams")
    check(R["stats"]["counters"]["malformed_checksum"] == S["stats"]["counters"]["filter_corrupted"], "corrupt crc: every damaged datagram was dropped by the checksum")
    check(S["stats"]["counters"]["retransmissions_data"] > 0, "corrupt crc: retransmitted")
    check(R["rx_verified"] == 60 and R["rx_mismatches"] == 0 and r.rc == 0, "corrupt crc: all 60 delivered intact")
    check(S["retransmitted_bytes_share"] > 0, "corrupt crc: retransmitted share reported")


def task_info(pid):
    out = {}
    for tid in os.listdir("/proc/%d/task" % pid):
        try:
            stat = open("/proc/%d/task/%s/stat" % (pid, tid)).read()
            status = open("/proc/%d/task/%s/status" % (pid, tid)).read()
        except OSError:
            continue
        comm = stat[stat.index("(") + 1 : stat.rindex(")")]
        if int(tid) == pid:
            comm = "main"  # sanitizer runtimes add threads that carry the process name too
        fields = stat[stat.rindex(")") + 2 :].split()
        processor = int(fields[36])  # field 39 of the line
        allowed = re.search(r"Cpus_allowed_list:\s*(\S+)", status).group(1)
        out.setdefault(comm, []).append((allowed, processor))
    return out


@scenario
def affinity():
    cpus = sorted(os.sched_getaffinity(0))
    a, b, c = cpus[0], cpus[1 % len(cpus)], cpus[2 % len(cpus)]
    r = receiver("aff_r", 1)
    s = Peer("aff_s", ["--dest", r.dest(), "--rate", "1000msg/s", "--duration", "2500ms", "--cpu-sender", str(a), "--cpu-receiver", str(b), "--cpu-app", str(c)])
    time.sleep(1.2)
    tasks = task_info(s.p.pid)
    s.wait()
    r.wait()
    clean(s, "affinity sender")
    want = {"mdp-send": a, "mdp-recv": b, "peer-gen": c, "peer-rx": c, "peer-evt": c, "main": c}
    for comm, cpu in want.items():
        threads = tasks.get(comm, [])
        check(len(threads) >= 1, "affinity: no thread named %s in %s" % (comm, sorted(tasks)))
        for allowed, processor in threads:
            check(allowed == str(cpu), "affinity: %s allowed on %s, expected %s" % (comm, allowed, cpu))
            check(processor == cpu, "affinity: %s last ran on %s, expected %s" % (comm, processor, cpu))
    check(s.summary["cpu_threads_known"] and s.summary["cpu_send_thread_s"] >= 0 and s.summary["cpu_app_threads_s"] >= 0 and s.summary["cpu_user_s"] + s.summary["cpu_system_s"] > 0, "affinity: per-thread cpu reported")
    bad = run_peer("aff_bad", ["--cpu-sender", "60000"])
    check(bad.rc == 2 and "cpu" in bad.out.lower(), "affinity: a CPU that does not exist is refused: %r" % bad.out[-200:])


def free_port_range(n):
    """A base such that n consecutive UDP ports on every address are free now."""
    import random

    for _ in range(200):
        base = random.randint(20000, 60000)
        socks = []
        try:
            for i in range(n):
                t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                socks.append(t)
                t.bind(("0.0.0.0", base + i))
            return base
        except OSError:
            continue
        finally:
            for t in socks:
                t.close()
    raise RuntimeError("no free port range")


@scenario
def auto_port():
    base = free_port_range(4)
    # no arguments about the endpoint: wildcard address, first free port from the base
    a = Peer("auto_a", ["--port-base", str(base), "--expect-sources", "1", "--duration", "60s"], listen="")
    check(a.port == base and "listening on 0.0.0.0:%d" % base in a.first, "auto port: first peer on the base: %r" % a.first)
    b = Peer("auto_b", ["--port-base", str(base), "--dest", str(base), "--count", "200"], listen="")
    check(b.port == base + 1, "auto port: second peer on the next port: %r" % b.first)
    # only the sender was told the other's port; the receiver confirms to the source address it saw
    b.wait()
    a.wait()
    clean(a, "auto receiver")
    clean(b, "auto sender")
    if a.summary and b.summary:
        check(a.summary["listen"] == "0.0.0.0:%d" % base and b.summary["listen"] == "0.0.0.0:%d" % (base + 1), "auto port: summary names the bound endpoint")
        check(a.summary["rx_verified"] == 200, "auto port: all messages arrived")
    # a port in use is skipped
    t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    t.bind(("0.0.0.0", base))
    c = Peer("auto_c", ["--port-base", str(base), "--duration", "300ms"], listen="")
    check(c.port == base + 1, "auto port: busy port skipped: %r" % c.first)
    c.wait()
    t.close()
    # a host without a port searches too; a port given is used as it is
    d = Peer("auto_d", ["--port-base", str(base + 2), "--duration", "300ms"], listen="127.0.0.1")
    check(d.port == base + 2 and "listening on 127.0.0.1:%d" % (base + 2) in d.first, "auto port: HOST alone: %r" % d.first)
    e = Peer("auto_e", ["--port-base", str(base), "--duration", "300ms"], listen=":%d" % (base + 3))
    check(e.port == base + 3, "auto port: :PORT: %r" % e.first)
    d.wait()
    e.wait()
    # every port of a small range taken: a clear error
    socks = []
    for i in range(3):
        t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        t.bind(("0.0.0.0", base + i))
        socks.append(t)
    p = subprocess.run([PEER, "--port-base", str(base), "--port-tries", "3"], capture_output=True, text=True, timeout=30)
    check(p.returncode == 2 and "no free UDP port" in p.stderr, "auto port: range exhausted: %d %r" % (p.returncode, p.stderr[-200:]))
    for t in socks:
        t.close()


@scenario
def block_sizes():
    # 9 MiB is above what 1 KiB blocks carry: the 4 KiB and 8 KiB blocks of the library's size model.
    for block in ("4KiB", "8KiB"):
        r = receiver("blk_r_" + block, 1, ["--block-size", block])
        s = run_peer("blk_s_" + block, ["--dest", r.dest(), "--count", "3", "--size", "9MiB", "--seed", "11", "--block-size", block, "--config", FAST])
        r.wait()
        clean(s, "block %s sender" % block)
        clean(r, "block %s receiver" % block)
        check(r.summary["rx_verified"] == 3 and r.summary["verification_clean"], "block %s: verified" % block)
        check(s.summary["tx_confirmed"] == 3, "block %s: confirmed" % block)


@scenario
def command_line():
    def refused(args, what):
        p = subprocess.run([PEER] + args, capture_output=True, text=True, timeout=30)
        check(p.returncode == 2 and p.stderr.strip() != "", "refused (%s): exit %s %r" % (what, p.returncode, p.stderr[-120:]))

    refused(["--size", "10"], "size below the test header")
    refused(["--size", "64:x"], "bad weight")
    refused(["--answer-size", "10"], "answer size below the test header")
    refused(["--answer-size", "64:x"], "bad answer size weight")
    refused(["--answer-size", "8MiB"], "answer size above what 1 KiB blocks carry (7.875 MiB)")
    refused(["--rate", "50%", "--dest", "127.0.0.1:9"], "percentage without reference")
    refused(["--pattern", "bi"], "bi without a destination")
    refused(["--profile", "fast"], "unknown profile")
    refused(["--rate", "fast"], "bad rate")
    refused(["--nonsense"], "unknown flag")
    refused(["--drop-rate", "2"], "probability above 1")
    refused(["--script", "lose@3"], "unknown fault action")
    refused(["--script", "drop@0"], "fault position 0")
    refused(["--script", "delay@2"], "delay without a time")
    refused(["--outage", "soon"], "bad outage")
    refused(["--verify=maybe"], "verify value")
    refused(["--size", "1.5KiB"], "fractional size")
    refused(["--outstanding", "0"], "outstanding below 1")
    refused(["--dest", "nowhere"], "bad destination")
    refused(["--listen", "127.0.0.1:99999"], "listen port out of range")
    refused(["--port-base", "0"], "port base 0")
    refused(["--config", "no_such_key=1"], "unknown library key")
    refused(["--size", "32MiB", "--config", "max_message_size=1M", "--dest", "127.0.0.1:9"], "size above max_message_size")
    refused(["--size", "8MiB", "--dest", "127.0.0.1:9"], "size above what 1 KiB blocks carry (7.875 MiB)")
    refused(["--size", "200MiB", "--block-size", "4KiB", "--dest", "127.0.0.1:9"], "size above what 4 KiB blocks carry (127.5 MiB)")
    refused(["--size", "600MiB", "--block-size", "8KiB", "--dest", "127.0.0.1:9"], "size above what 8 KiB blocks carry (511 MiB)")
    refused(["--block-size", "2KiB"], "block size that is not 1, 4 or 8 KiB")
    refused(["--block-size", "1500"], "a packet size is not a block size")
    refused(["--config", "block_size=3K"], "block size in --config")
    refused(["--config", "block_size=4K", "--block-size", "4KiB"], "block size given twice")
    refused(["--config", "max_message_size=9M"], "max_message_size above what 1 KiB blocks carry")
    refused(["--config", "max_packet_size=1472"], "removed key")
    p = subprocess.run([PEER, "--help"], capture_output=True, text=True, timeout=30)
    check(p.returncode == 0 and "--profile" in p.stdout, "--help")
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs", "config-keys.md")) as f:
        keys = [line.split("`")[1] for line in f if line.startswith("| `")]
    words = set(p.stdout.replace(",", " ").split())
    check(keys and all(k in words for k in keys), "--help lists every library key: missing %s" % [k for k in keys if k not in words])
    # a file of the results that cannot be opened, or written: named on standard error, exit status 2
    for flag in ("--json", "--verdicts", "--summary-csv", "--csv"):
        for path in (os.path.join(WORK, "no-such-directory", "out"), "/dev/full"):
            p = subprocess.run([PEER, "--listen", LOCAL + ":0", "--duration", "200ms", "--quiet", "--log-level", "error", flag, path],
                               capture_output=True, text=True, timeout=60)
            check(p.returncode == 2 and "cannot write " + path in p.stderr,
                  "unwritable %s %s: exit %s %r" % (flag, path, p.returncode, p.stderr[-200:]))


def run_records(scenario_name):
    """The peers of a scenario as one run record: it validates against the schema (run.json and series.csv written and read
    back), a clean scenario of the table is eligible for goodput claims, and a record with an unknown or a missing field,
    a figure turned into a zero, or a series that is not the record's does not validate."""
    made = [p for p in created if p.summary is not None and all(os.path.exists(f) for f in (p.json, p.csv, p.verdicts))]
    if not made:
        return
    label = "run record of " + scenario_name
    if not fingerprint_once:
        fingerprint_once.append(fingerprint.fingerprint(None))
    entries = [{"name": os.path.basename(p.base), "json": p.json, "csv": p.csv, "verdicts": p.verdicts} for p in made]
    try:
        record, series = run_record.build(entries, fingerprint_once[0], PEER, RUN_SCHEMA)
    except run_record.RunRecordError as e:
        check(False, "%s: %s" % (label, e))
        return
    out = os.path.join(WORK, "run_" + scenario_name)
    path = run_record.write(out, record, series, RUN_SCHEMA)
    for e in validate_run.validate(path):
        check(False, "%s: %s" % (label, e))
    if scenario_name in TABLE:
        check(record["verdicts"]["eligible"] and not record["verdicts"]["failed"], "%s: not eligible: %s" % (label, record["verdicts"]))
        check(len(record["peers"]) == len(made) and record["series"]["rows"] > 0, "%s: peers and series" % label)
    # the same record, damaged in the ways a defect would damage it: each must fail
    import copy

    def damaged(what, change):
        r = copy.deepcopy(record)
        change(r)
        bad = os.path.join(out, "damaged")
        os.makedirs(bad, exist_ok=True)
        with open(os.path.join(bad, "run.json"), "w") as f:
            json.dump(r, f)
        with open(os.path.join(bad, "series.csv"), "w") as f:
            f.write(series)
        check(validate_run.validate(bad) != [], "%s: %s passed validation" % (label, what))

    first = lambda r: r["peers"][0]
    damaged("an unknown field of the summary", lambda r: first(r)["summary"].__setitem__("surprise", 1))
    damaged("a missing field of the summary", lambda r: first(r)["summary"].pop("msgs_per_s"))
    damaged("an unknown top-level field", lambda r: r.__setitem__("surprise", 1))
    damaged("an unknown library counter", lambda r: first(r)["summary"]["stats"]["counters"].__setitem__("surprise", 1))
    damaged("an unknown key of the collectors", lambda r: first(r)["collectors"].__setitem__("surprise", 1))
    damaged("a missing fingerprint section", lambda r: r["fingerprint"].pop("cpu"))
    damaged("a missing verdict", lambda r: first(r)["verdicts"]["verdicts"].pop("integrity"))
    damaged("verdicts of the run that are not the peers'", lambda r: r["verdicts"]["verdicts"].__setitem__(
        "integrity", "fail" if r["verdicts"]["verdicts"]["integrity"] != "fail" else "pass"))
    damaged("a series of another length", lambda r: r["series"].__setitem__("rows", r["series"]["rows"] + 1))


def main():
    names = [n for n, f in globals().items() if getattr(f, "is_scenario", False)]
    for n in names:
        if (ONLY and n != ONLY) or (not ONLY and getattr(globals()[n], "is_heavy", False)):
            continue
        before = len(failures)
        t = time.time()
        print("== %s" % n, flush=True)
        created.clear()
        try:
            globals()[n]()
            run_records(n)
        except Exception as e:  # a crash of a scenario is a failure, not a hang
            import traceback

            traceback.print_exc()
            check(False, "%s raised %r" % (n, e))
        print("   %s (%.1fs)" % ("ok" if len(failures) == before else "FAILED", time.time() - t), flush=True)
    if failures:
        print("\n%d checks failed (outputs in %s)" % (len(failures), WORK))
        return 1
    print("\nall peer scenarios passed")
    return 0


sys.exit(main())
