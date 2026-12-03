#!/usr/bin/env python3
"""run_bench_tests.py UDP_MMSG TCP_FRAMED MDP_PEER

Self-tests of the baselines of tools/bench on loopback. Nothing here reads the speed of the machine: counts, sets and verdicts
only.

  * each baseline, both profiles, one-way and request/response, every flag variant (batch, cork, read size, chunk size): the
    sender and the receiver drain, every payload is verified, the bytes the sender handed over are those the receiver
    verified (exactly for TCP; for UDP the difference is the loss the receiver accounts for), and the summary, the statistics
    and the CSV series validate against the schemas of mdp_peer;
  * a corrupted byte is caught (the receiver's integrity verdict fails and the exit status is 1) and the same run without it
    passes: the mutation-style negative test;
  * the run record of one pair of each baseline (collectors attached) validates, and the cpu_ns_per_msg of every process is
    in relation with its CPU and the messages it sent and received (the check of mdp_peer's run checks that holds the
    responder's figure);
  * the responder of known cost (`--work-ns`): the configured CPU time is spent on every request (a lower bound that holds by
    construction) and the record says so; the harness's known-answer checks (tools/bench/validate) are built on it;
  * iperf2: the parser against recorded lines, the wrapper says `unavailable (reason)` and writes nothing when there is no
    iperf2 (a missing program, iperf3), and with iperf2 present a run is written, not verified, labelled wire rate and not
    eligible, with its version in the fingerprint.
"""
import csv
import json
import os
import re
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, os.path.join(ROOT, "tools", "collect"))
sys.path.insert(0, os.path.join(ROOT, "tests", "metrics"))
import baseline  # noqa: E402
import check_stats_output  # noqa: E402
import iperf  # noqa: E402
import metric_checks  # noqa: E402
import validate_run  # noqa: E402

UDP, TCP, PEER = sys.argv[1:4]
WORK = tempfile.mkdtemp(prefix="bench_test_")
PEER_SCHEMA = json.load(open(os.path.join(ROOT, "docs", "peer-summary-schema.json")))
STATS_SCHEMA = json.load(open(os.path.join(ROOT, "docs", "stats-schema.json")))
LOCAL = "127.0.0.1"
failures = []
runs = [0]
# a sanitizer build is slow and holds memory back: the memory verdict gets room, and the load is paced
SANITIZED = any(("/%s/" % d) in os.path.abspath(UDP) for d in ("asan", "tsan"))


def check(cond, what):
    if not cond:
        failures.append(what)
        print("  FAILED: " + what)


def pair(exe, load, receiver_extra=(), sender_extra=()):
    """Runs a receiver and a sender; returns (sender, receiver) as (exit code, summary, verdicts, csv path, output)."""
    runs[0] += 1
    print("  run %d: %s %s" % (runs[0], os.path.basename(exe), " ".join(list(load["common"]) + list(load["sender"]) + list(receiver_extra))), flush=True)
    base = os.path.join(WORK, "run%d" % runs[0])
    os.makedirs(base)

    def files(name):
        return {"json": os.path.join(base, name + ".json"), "csv": os.path.join(base, name + ".csv"),
                "verdicts": os.path.join(base, name + ".verdicts.json")}

    rf, sf = files("r"), files("s")

    def cmd(f, extra):
        return [exe, "--json", f["json"], "--csv", f["csv"], "--verdicts", f["verdicts"], "--drain-timeout", "20s",
                "--linger", "150ms"] + list(extra)

    rx = subprocess.Popen(cmd(rf, ["--listen", LOCAL + ":0", "--expect-sources", "1"] + list(load["common"]) + list(receiver_extra)),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    line = rx.stdout.readline()
    m = re.search(r"listening on \S+:(\d+)", line)
    if not m:
        rx.kill()
        check(False, "no listening line: %r" % line)
        return None
    tx = subprocess.run(cmd(sf, ["--listen", LOCAL + ":0", "--dest", "%s:%s" % (LOCAL, m.group(1))] + list(load["common"])
                            + list(load["sender"]) + list(sender_extra)),
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
    rout, _ = rx.communicate(timeout=120)

    def doc(f, code, out):
        s = json.load(open(f["json"])) if os.path.exists(f["json"]) else None
        v = json.load(open(f["verdicts"])) if os.path.exists(f["verdicts"]) else None
        return {"code": code, "s": s, "v": v, "csv": f["csv"], "out": out}

    return doc(sf, tx.returncode, tx.stdout), doc(rf, rx.returncode, line + (rout or ""))


def validate(d, label):
    """The summary and the statistics against the schemas, the CSV against the statistics, the verdicts against the rules."""
    if d["s"] is None or d["v"] is None:
        check(False, "%s: no summary or verdicts written (exit %s)\n%s" % (label, d["code"], d["out"][-1500:]))
        return False
    errors = []
    check_stats_output.check(d["s"], PEER_SCHEMA, PEER_SCHEMA, "$", errors)
    errors += check_stats_output.check_stats(STATS_SCHEMA, d["s"]["stats"], d["csv"], exact_rows=False)
    for e in errors:
        check(False, "%s: %s" % (label, e))
    import verify_run
    report, ok = verify_run.check_run([d["csv"][:-4] + ".verdicts.json"], PEER, [d["csv"][:-4] + ".json"])
    for e in report.get("errors", []):
        check(False, "%s: verdicts: %s" % (label, e))
    return not errors and ok


def load(pattern="uni", size="64", count=500, rate=0, outstanding=0, profile="iops"):
    common = ["--pattern", pattern, "--profile", profile, "--size", size]
    sender = ["--count", str(count)]
    if rate:
        sender += ["--rate", str(rate)]
    if outstanding:
        sender += ["--outstanding", str(outstanding)]
    return {"common": common, "sender": sender}


def drained_and_verified(tx, rx, label, lossless):
    """What every run owes: drained, verified, and the bytes sent are the bytes received (up to the loss the receiver accounts
    for when the transport may lose)."""
    ok = validate(tx, label + " sender") & validate(rx, label + " receiver")
    if not ok:
        return
    S, R = tx["s"], rx["s"]
    reqresp = S["pattern"] == "reqresp"
    check(S["drain_completed"] and R["drain_completed"], "%s: both drained" % label)
    check(S["verify"] and R["verify"], "%s: verification on" % label)
    sent = S["tx_messages"]
    check(sent > 0, "%s: the sender sent messages" % label)
    # the load: sent = verified + missing at the receiver, bytes likewise (a message is as large as every other)
    size = S["tx_payload_bytes"] // sent if sent else 0
    check(R["rx_verified"] + R["rx_missing"] == sent and R["rx_mismatches"] == 0 and R["rx_duplicates"] == 0,
          "%s: the sender sent %d, the receiver verified %d and misses %d, %d mismatches, %d duplicates" % (
              label, sent, R["rx_verified"], R["rx_missing"], R["rx_mismatches"], R["rx_duplicates"]))
    check(R["rx_verified_bytes"] == R["rx_verified"] * size, "%s: verified bytes" % label)
    check(S["tx_confirmed"] == R["rx_verified"], "%s: the sender's confirmed (%d) is what the receiver verified (%d)" % (
        label, S["tx_confirmed"], R["rx_verified"]))
    if reqresp:
        check(R["responses_sent"] == R["rx_verified"], "%s: the responder answered every request it took" % label)
        check(S["responses_received"] + S["late_responses"] <= R["responses_sent"], "%s: no response from nowhere" % label)
        check(S["rx_verified"] == S["responses_received"], "%s: the requester verified its responses" % label)
        check(S["rtt_count"] == S["responses_received"], "%s: a round trip per response" % label)
    if lossless:
        check(R["rx_missing"] == 0 and S["tx_timed_out"] == 0, "%s: nothing lost on a stream" % label)
        check(tx["code"] == 0 and rx["code"] == 0, "%s: exit status %s / %s: %s %s" % (label, tx["code"], rx["code"], S["failure"], R["failure"]))
        check(R["rx_verified_bytes"] == S["tx_payload_bytes"], "%s: payload bytes sent = received" % label)
        cs, cr = S["stats"]["counters"], R["stats"]["counters"]
        check(cs["tx_data_bytes"] == cr["rx_data_bytes"] and cs["tx_data_packets"] == cr["rx_data_packets"],
              "%s: bytes and frames the sender wrote (%d, %d) are those the receiver read (%d, %d)" % (
                  label, cs["tx_data_bytes"], cs["tx_data_packets"], cr["rx_data_bytes"], cr["rx_data_packets"]))
        if not reqresp:
            check(S["primary_label"] == "wire rate" and R["primary_label"] == "goodput", "%s: labels %s / %s" % (
                label, S["primary_label"], R["primary_label"]))
    else:
        check(S["primary_label"] == "wire rate" and R["primary_label"] == "wire rate", "%s: raw UDP is labelled wire rate" % label)
        # lost datagrams are accounted, not hidden: when the run is clean everything arrived
        if R["rx_missing"] == 0:
            check(tx["code"] == 0 and rx["code"] == 0, "%s: a lossless run passes (exit %s / %s)" % (label, tx["code"], rx["code"]))
            check(R["rx_verified_bytes"] == S["tx_payload_bytes"], "%s: payload bytes sent = received" % label)
        else:
            check(tx["code"] == 1, "%s: loss is a failed verdict at the sender" % label)


def cpu_figures():
    """The CPU of a process over the messages it handled (sent, responses sent, received) against the CPU it used: the check
    that holds the responder's figure, on runs long enough for the window to be most of the life of the process. A run of a few
    hundred messages is mostly start-up and is not judged."""
    for name, exe, extra in (("udp_mmsg", UDP, []), ("tcp_framed", TCP, [])):
        print("== %s cpu per message" % name)
        r = pair(exe, load(pattern="reqresp", size="256", count=30000, outstanding=16), receiver_extra=extra, sender_extra=extra)
        if not r:
            continue
        for who, d in (("sender", r[0]), ("receiver", r[1])):
            if d["s"] is None:
                check(False, "%s %s: no summary" % (name, who))
                continue
            try:
                bad = metric_checks.cpu_per_message_handled({"peers": [{"name": who, "s": d["s"]}]})
            except metric_checks.NotApplicable:
                bad = []
            for b in bad:
                check(False, "%s: %s" % (name, b))
            if who == "receiver":
                check(d["s"]["responses_sent"] > 0 and d["s"]["cpu_ns_per_msg"] > 0, "%s: the responder reports its CPU per message" % name)


# ---- the runs ---------------------------------------------------------------------------------------------------------

UDP_PACE = 2000 if SANITIZED else 5000


def native_matrix():
    for name, exe, lossless in (("udp_mmsg", UDP, False), ("tcp_framed", TCP, True)):
        rate = 0 if lossless else UDP_PACE
        print("== %s" % name)
        # iops: one-way and request/response; bulk: one-way and request/response
        for label, ld, extra in (
            ("iops uni", load(count=400, rate=rate), ()),
            ("iops reqresp 4KiB", load(pattern="reqresp", size="4KiB", count=300, outstanding=8), ()),
            ("iops uni 1KiB unbatched", load(size="1KiB", count=300, rate=rate), ["--batch", "1"]),
            ("iops uni batch 16", load(size="1KiB", count=300, rate=rate), ["--batch", "16"]),
            ("bulk uni 1MiB", load(profile="bulk", count=6, rate=20 if not lossless else 0), ()),
            ("bulk reqresp 1MiB", load(profile="bulk", pattern="reqresp", count=6, outstanding=2), ()),
        ):
            r = pair(exe, ld, receiver_extra=extra, sender_extra=extra)
            if r:
                drained_and_verified(r[0], r[1], "%s %s" % (name, label), lossless)
    # the flags of tcp_framed: a read smaller than a message, the largest read, writev batches, corking, no TCP_NODELAY
    print("== tcp_framed flags")
    for label, extra in (("bufsize 64 B", ["--bufsize", "64"]), ("bufsize 128 KiB", ["--bufsize", "128KiB"]),
                         ("bufsize 4 KiB, batch 32", ["--bufsize", "4KiB", "--batch", "32"]),
                         ("batch 8 cork", ["--batch", "8", "--cork"]), ("nodelay off", ["--nodelay", "false"]),
                         ("sndbuf 128 KiB", ["--sndbuf", "128KiB", "--rcvbuf", "128KiB"])):
        for pat in ("uni", "reqresp"):
            ld = load(pattern=pat, size="4KiB" if pat == "reqresp" else "1KiB", count=300, outstanding=8 if pat == "reqresp" else 0)
            r = pair(TCP, ld, receiver_extra=extra, sender_extra=extra)
            if r:
                drained_and_verified(r[0], r[1], "tcp_framed %s %s" % (label, pat), True)
    # udp_mmsg: a message cut into several datagrams, the batch of the receiver
    print("== udp_mmsg flags")
    for label, extra in (("chunk 512", ["--chunk", "512"]), ("chunk 1400 batch 1", ["--chunk", "1400", "--batch", "1"]),
                         ("chunk 8192 batch 64", ["--chunk", "8192", "--batch", "64"])):
        ld = load(size="6KiB", count=200, rate=UDP_PACE)
        r = pair(UDP, ld, receiver_extra=extra, sender_extra=extra)
        if r:
            drained_and_verified(r[0], r[1], "udp_mmsg %s" % label, False)


def corruption():
    """The mutation-style negative test: a bit flipped after the checksum is caught by the integrity verdict, the run ends
    with exit status 1 and is not eligible; the same run without the flip passes."""
    for name, exe, rate in (("udp_mmsg", UDP, UDP_PACE), ("tcp_framed", TCP, 0)):
        print("== %s corruption" % name)
        ld = load(count=300, rate=rate)
        clean = pair(exe, ld)
        if clean:
            tx, rx = clean
            check(validate(tx, name + " control sender") & validate(rx, name + " control receiver"), "%s control validates" % name)
            if rx["v"]:
                check(rx["v"]["verdicts"]["integrity"]["status"] == "pass", "%s: the unmutated run passes integrity" % name)
        bad = pair(exe, ld, sender_extra=["--inject-corruption", "50"])
        if bad:
            tx, rx = bad
            validate(rx, name + " mutated receiver")
            R = rx["s"]
            check(R["rx_mismatches"] == 6 and R["rx_mismatch_checksum"] == 6,
                  "%s: 6 of 300 messages were flipped, the receiver counts %s mismatches" % (name, R["rx_mismatches"]))
            check(rx["v"]["verdicts"]["integrity"]["status"] == "fail" and not rx["v"]["eligible"], "%s: integrity fails, not eligible" % name)
            check(rx["code"] == 1 and R["exit_status"] == 1 and "failed verification" in R["failure"], "%s: exit status 1: %r" % (name, R["failure"]))
            check(R["verification_clean"] is False and R["primary_label"] == "wire rate", "%s: not clean, wire rate" % name)
        # without verification the flip is not seen: the run says so (integrity unavailable), and is not eligible either
        quiet = pair(exe, ld, sender_extra=["--no-verify"], receiver_extra=["--no-verify"])
        if quiet:
            rx = quiet[1]
            if rx["v"]:
                check(rx["v"]["verdicts"]["integrity"]["status"] == "unavailable" and not rx["v"]["eligible"],
                      "%s: without verification integrity is unavailable and the run not eligible" % name)


def known_cost():
    """The responder of known cost (--work-ns, --work-initial-ns): every request answered spends the configured CPU time first.
    What is asserted is a count and a lower bound that holds by construction (the loop ends when the thread's CPU clock has
    advanced by the work), never a speed: the number of requests worked, the work the process says it spent (at least the
    configured work for every request), and the CPU the process used (at least what it says it spent)."""
    for name, exe, rate in (("udp_mmsg", UDP, UDP_PACE), ("tcp_framed", TCP, 0)):
        print("== %s known cost" % name)
        n, w = 300, 20000
        run = pair(exe, load(pattern="reqresp", size="256", count=n, rate=rate, outstanding=8), receiver_extra=["--work-ns", str(w)])
        if not run:
            continue
        tx, rx = run
        validate(rx, name + " responder of known cost")
        cfg = dict(kv.split("=") for kv in rx["s"]["library_config"].split(";") if "=" in kv)
        check(cfg.get("work_ns") == str(w), "%s: the record says the work configured: %s" % (name, rx["s"]["library_config"]))
        done = int(cfg.get("work_requests", -1))
        check(done == rx["s"]["responses_sent"] if "responses_sent" in rx["s"] else done >= n, "%s: every request answered was worked on (%s)" % (name, done))
        check(int(cfg.get("work_spent_ns", 0)) >= done * w, "%s: the work spent is at least %d x %d ns: %s" % (name, done, w, cfg.get("work_spent_ns")))
        cpu_ns = (rx["s"]["cpu_user_s"] + rx["s"]["cpu_system_s"]) * 1e9
        check(cpu_ns >= 0.9 * int(cfg.get("work_spent_ns", 0)), "%s: the process used at least the CPU it spent on work (%d ns of %s)" % (name, cpu_ns, cfg.get("work_spent_ns")))
        check("work_ns" not in tx["s"]["library_config"], "%s: the requester spends no work" % name)
    print("== ramp")
    run = pair(TCP, load(pattern="reqresp", size="256", count=200, outstanding=8), receiver_extra=["--work-ns", "1000", "--work-initial-ns", "30000", "--work-initial-for", "3600s"])
    if run:
        cfg = dict(kv.split("=") for kv in run[1]["s"]["library_config"].split(";") if "=" in kv)
        check(int(cfg["work_spent_ns"]) >= 200 * 30000, "a ramp as long as the run: every request pays the initial work (%s)" % cfg["work_spent_ns"])


def records():
    """A pair of each baseline as a run record with the collectors: it validates, the record's verdicts are the peers' put
    together, the fingerprint is there."""
    cases = [("udp_mmsg", ["--count", "300", "--rate", str(UDP_PACE)]),
             ("tcp_framed", ["--count", "300", "--pattern", "reqresp", "--size", "4KiB", "--outstanding", "8"]),
             ("tcp_framed", ["--count", "4", "--profile", "bulk"])]
    for i, (kind, args) in enumerate(cases):
        print("== record %s %s" % (kind, " ".join(args)))
        out = os.path.join(WORK, "record%d" % i)
        bench_dir = os.path.dirname(UDP if kind == "udp_mmsg" else TCP)
        code = baseline.main([kind, "--out", out, "--peer", PEER, "--bench-dir", bench_dir] + args)
        check(code in (0, 1), "%s: baseline.py exit %s" % (kind, code))
        if os.path.exists(os.path.join(out, "run.json")):
            errors = validate_run.validate(out)
            check(not errors, "%s: the record does not validate: %s" % (kind, errors[:3]))
            rec = json.load(open(os.path.join(out, "run.json")))
            check({p["summary"]["tool"] for p in rec["peers"]} == {kind}, "%s: tool names" % kind)
            check(all(p["collectors"].get("available", True) for p in rec["peers"]), "%s: collectors attached" % kind)
            check(rec["verdicts"]["failed"] == [] or kind == "udp_mmsg", "%s: no verdict failed: %s" % (kind, rec["verdicts"]["failed"]))
            # a damaged copy must fail: a peer that says pass where the evidence says fail
            if kind == "tcp_framed":
                bad = json.loads(json.dumps(rec))
                bad["peers"][1]["summary"]["rx_mismatches"] = 3
                errors = validate_run.validate_record(bad, os.path.join(out, "series.csv"), json.load(open(validate_run.SCHEMA)))
                check(errors, "a record whose summary disagrees with its verdicts validates")
        else:
            check(False, "%s: no record written" % kind)


def iperf_checks():
    print("== iperf2")
    # the parser, on the lines iperf 2.2.1 printed (`iperf -y C`)
    tcp = "20261203080248,127.0.0.1,41562,127.0.0.1,5611,1,0.0-1.0,664734064,5290325785"
    udp_server = "20261203080254,127.0.0.1,34051,127.0.0.1,5612,1,0.0-1.0,26218496,209737690,0.001,0,25604,0.000,0"
    udp_client = "20261203080254,127.0.0.1,34051,127.0.0.1,5612,1,0.0-1.0,26218496,209727205,-nan,0,-1,-0.000,0"
    p = iperf.parse_csv("\n".join(["warning: something", tcp, udp_server, udp_client, "1,2,3"]))
    check(len(p) == 3, "iperf lines parsed: %d" % len(p))
    check(p[0]["bytes"] == 664734064 and p[0]["bits_per_s"] == 5290325785 and p[0]["end_s"] == 1.0, "iperf tcp line")
    check(p[1]["lost"] == 0 and p[1]["total"] == 25604 and p[1]["jitter_ms"] == 0.001, "iperf udp server line")
    check(p[2]["jitter_ms"] is None and p[2]["total"] == -1, "iperf udp client line (jitter is nan)")
    # the wrapper without iperf2: a program that is not there, and iperf3 under the name iperf
    wrapper = [sys.executable, os.path.join(ROOT, "tools", "bench", "iperf.py")]
    empty = tempfile.mkdtemp(prefix="nopath_", dir=WORK)
    out = os.path.join(WORK, "unavailable")
    r = subprocess.run(wrapper + ["tcp", "--out", out, "--peer", PEER, "--count", "10"], capture_output=True, text=True, env={"PATH": empty})
    check(r.returncode == 3 and r.stdout.startswith("unavailable (no `iperf` in PATH)"), "no iperf: %r exit %d" % (r.stdout, r.returncode))
    check(not os.path.exists(os.path.join(out, "run.json")), "no iperf: nothing written")
    fake = tempfile.mkdtemp(prefix="iperf3_", dir=WORK)
    path = os.path.join(fake, "iperf")
    with open(path, "w") as f:
        f.write("#!/bin/sh\necho 'iperf 3.9 (cJSON 1.7.13)'\n")
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
    r = subprocess.run(wrapper + ["--version"], capture_output=True, text=True, env={"PATH": fake})
    check(r.returncode == 3 and r.stdout.startswith("unavailable (") and "iperf" in r.stdout, "not iperf2: %r exit %d" % (r.stdout, r.returncode))
    # with iperf2 present: a run
    try:
        iperf.find()
    except iperf.Unavailable as e:
        print("  SKIPPED: iperf2 is not available here (%s); the run of the wrapper was not tested" % e)
        return
    for proto, args in (("tcp", ["--count", "5000", "--size", "1024"]), ("udp", ["--duration", "1s", "--size", "1024", "--rate-bps", "50e6"]),
                        ("udp", ["--duration", "1s", "--profile", "bulk", "--rate-bps", "100e6"]),
                        ("tcp", ["--count", "8", "--size", "1048576", "--profile", "bulk"])):
        out = os.path.join(WORK, "iperf_%s_%s" % (proto, args[-1]))
        code = baseline.main(["iperf_" + proto, "--out", out, "--peer", PEER] + args)
        check(code == 0, "iperf %s: exit %s" % (proto, code))
        if not os.path.exists(os.path.join(out, "run.json")):
            check(False, "iperf %s: no record" % proto)
            continue
        check(not validate_run.validate(out), "iperf %s: the record validates" % proto)
        rec = json.load(open(os.path.join(out, "run.json")))
        check(rec["fingerprint"]["tools"]["iperf"].startswith("iperf version 2."), "iperf %s: the version is in the fingerprint" % proto)
        check(not rec["verdicts"]["eligible"] and rec["verdicts"]["verdicts"]["integrity"] == "not_applicable" or
              rec["verdicts"]["verdicts"]["integrity"] in ("unavailable", "not_applicable"), "iperf %s: integrity is not claimed" % proto)
        check(not rec["verdicts"]["eligible"], "iperf %s: not eligible for goodput claims" % proto)
        for p in rec["peers"]:
            s = p["summary"]
            check(s["tool"] == "iperf2" and not s["verify"] and s["primary_label"] == "wire rate" and s["rx_verified"] == 0,
                  "iperf %s %s: not verified, wire rate" % (proto, p["name"]))
            check(p["verdicts"]["verdicts"]["integrity"]["status"] in ("unavailable", "not_applicable"), "iperf %s: no integrity verdict" % proto)
        if proto == "udp" and "bulk" in args:
            check(all(p["summary"]["size_spec"] == "65507" for p in rec["peers"]), "iperf udp bulk: a message is at most one datagram")
        rx = next(p["summary"] for p in rec["peers"] if p["name"] == "receiver")
        tx = next(p["summary"] for p in rec["peers"] if p["name"] == "sender")
        if proto == "tcp":
            check(tx["tx_payload_bytes"] == rx["stats"]["counters"]["rx_bytes"], "iperf tcp: bytes the client wrote are the bytes the server read")


def two_requesters():
    """F-036: a responder with two requesters numbers the responses of each in its own stream: every verdict of all three processes holds
    (one counter for the process made each requester see the numbers of the other's responses as gaps)."""
    for name, exe, lossless in (("udp_mmsg", UDP, False), ("tcp_framed", TCP, True)):
        print("== %s with two requesters" % name)
        ld = load(pattern="reqresp", size="4KiB", count=300, outstanding=8)
        runs[0] += 1
        base = os.path.join(WORK, "run%d" % runs[0])
        os.makedirs(base)

        def cmd(tag, extra):
            return [exe, "--json", os.path.join(base, tag + ".json"), "--csv", os.path.join(base, tag + ".csv"),
                    "--verdicts", os.path.join(base, tag + ".verdicts.json"), "--drain-timeout", "20s", "--linger", "150ms"] + list(extra)

        rx = subprocess.Popen(cmd("r", ["--listen", LOCAL + ":0", "--expect-sources", "2"] + ld["common"]), stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True)
        line = rx.stdout.readline()
        m = re.search(r"listening on \S+:(\d+)", line)
        if not m:
            rx.kill()
            check(False, "%s: no listening line: %r" % (name, line))
            continue
        dest = ["--dest", "%s:%s" % (LOCAL, m.group(1))]
        txs = [subprocess.Popen(cmd("s%d" % i, ["--listen", LOCAL + ":0"] + dest + ld["common"] + ld["sender"]), stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True) for i in (1, 2)]
        outs = [t.communicate(timeout=120)[0] for t in txs]
        rout, _ = rx.communicate(timeout=120)
        for tag, code, out in (("s1", txs[0].returncode, outs[0]), ("s2", txs[1].returncode, outs[1]), ("r", rx.returncode, line + (rout or ""))):
            d = {"code": code, "out": out, "csv": os.path.join(base, tag + ".csv")}
            for key, ext in (("s", ".json"), ("v", ".verdicts.json")):
                path = os.path.join(base, tag + ext)
                d[key] = json.load(open(path)) if os.path.exists(path) else None
            if not validate(d, "%s two requesters %s" % (name, tag)):
                continue
            check(d["v"]["failed"] == [], "%s two requesters %s: every verdict holds, failed: %r" % (name, tag, d["v"]["failed"]))
            check(code == 0, "%s two requesters %s: exit status 0, was %s" % (name, tag, code))
            if tag != "r":
                check(d["s"]["responses_received"] == 300, "%s two requesters %s: every request answered: %r" % (name, tag, d["s"]["responses_received"]))


def main():
    native_matrix()
    two_requesters()
    corruption()
    known_cost()
    cpu_figures()
    records()
    iperf_checks()
    if failures:
        print("\n%d checks failed (outputs in %s)" % (len(failures), WORK))
        return 1
    print("\nall baseline checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
