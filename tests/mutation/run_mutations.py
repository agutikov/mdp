#!/usr/bin/env python3
"""run_mutations.py MDP_PEER: the verdicts catch what they are meant to catch.

MDP_PEER is mdp_peer of a build made with -Dmutations=true. Each mutation (a switch in the library or in the peer,
selected by the environment variable MDP_MUTATION) breaks one thing; a sender and a receiver run on loopback with it on
at one end, and the verdict documents of both are judged by tools/verify_run.py. The mutation must be caught by the
verdict meant for it, and only by verdicts that plausibly follow from it (the table says which); the run is
ineligible for goodput claims; the peer with the defect exits 1 and the other one 0. The same scenario without the
mutation must pass every verdict (an unmutated run in the mutation build is a control, not an assumption).

  skip_dedup          at the receiver  a message that was received before is delivered again       unique_delivery
  corrupt_after_crc   at the sender    a byte of every 7th message changed after its checksum,    integrity at the receiver (a gap follows:
                                       before it is sent                                          unique_delivery)
  leak_buffer         at the receiver  a buffer the size of the message is never freed            bounded_memory
  stall_drain         at the sender    the confirmation of every 100th message never reaches the  eventual_completion, loss_accounting
                                       application

No timing is asserted: a run ends when its messages are counted, and the verdicts are functions of counts and progress.
"""
import json
import os
import re
import socket
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import verify_run  # noqa: E402

PEER = sys.argv[1]
LOCAL = "127.0.0.1"
COMMON = ["--log-level", "warn", "--stats-interval", "50ms", "--linger", "150ms", "--drain-timeout", "30s"]
FAST = "packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60"
WORK = tempfile.mkdtemp(prefix="mdp_mutation_")
failures = []
counter = [0]


def check(cond, what):
    if not cond:
        failures.append(what)
        print("  FAILED: " + what)


class Peer:
    def __init__(self, name, args, mutation=None):
        counter[0] += 1
        base = os.path.join(WORK, "%02d_%s" % (counter[0], name))
        self.json, self.verdicts = base + ".json", base + ".verdicts.json"
        env = dict(os.environ)
        env.pop("MDP_MUTATION", None)
        if mutation:
            env["MDP_MUTATION"] = mutation
        cmd = [PEER, "--listen", LOCAL + ":0", "--json", self.json, "--verdicts", self.verdicts, "--config", FAST] + COMMON + args
        self.p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
        line = self.p.stdout.readline()
        while line.startswith("[") and "listening on" not in line:
            line = self.p.stdout.readline()
        m = re.search(r"listening on (\S+):(\d+)", line)
        self.port = int(m.group(2)) if m else None
        self.out = line

    def dest(self):
        return "%s:%d" % (LOCAL, self.port)

    def wait(self):
        out, _ = self.p.communicate(timeout=300)
        self.out += out
        return self.p.returncode


def run_pair(name, sender_args, mutation=None, target=None):
    """A receiver and a sender; `mutation` is on at `target` (sender or receiver). Returns the exit codes and the verify_run report."""
    rx = Peer(name + "_rx", ["--expect-sources", "1", "--duration", "60s"], mutation if target == "receiver" else None)
    tx = Peer(name + "_tx", ["--dest", rx.dest()] + sender_args, mutation if target == "sender" else None)
    codes = {"sender": tx.wait(), "receiver": rx.wait()}
    report, ok = verify_run.check_run([tx.verdicts, rx.verdicts], PEER, [tx.json, rx.json])
    docs = {"sender": json.load(open(tx.verdicts)), "receiver": json.load(open(rx.verdicts))}
    return codes, report, ok, docs


# mutation: (the peer it is on at, the peer whose verdicts catch it, sender arguments, verdicts that must fail there,
#            verdicts that may fail there, the verdict that must be a pass in the control)
MUTATIONS = {
    "skip_dedup": ("receiver", "receiver", ["--count", "3000", "--size", "512", "--outstanding", "64", "--dup-rate", "0.2"],
                   {"unique_delivery"}, {"unique_delivery"}, None),
    "corrupt_after_crc": ("sender", "receiver", ["--count", "3000", "--size", "4KiB", "--outstanding", "64"],
                          {"integrity"}, {"integrity", "unique_delivery"}, None),
    "leak_buffer": ("receiver", "receiver", ["--count", "40000", "--size", "4KiB", "--outstanding", "64"],
                    {"bounded_memory"}, {"bounded_memory"}, "bounded_memory"),
    "stall_drain": ("sender", "sender", ["--count", "1000", "--size", "512", "--outstanding", "64", "--drain-timeout", "2s"],
                    {"eventual_completion", "loss_accounting"}, {"eventual_completion", "loss_accounting"}, None),
}

for mutation, (target, caught_at, args, must, may, control_verdict) in MUTATIONS.items():
    print("== %s (on at the %s, caught at the %s)" % (mutation, target, caught_at))
    other = "receiver" if caught_at == "sender" else "sender"
    # control: the same scenario, the same build, the mutation not selected
    codes, report, ok, docs = run_pair(mutation + "_control", args)
    check(ok, "%s control: the documents disagree with the rules or the summaries: %s" % (mutation, report["errors"]))
    check(codes == {"sender": 0, "receiver": 0}, "%s control: exit statuses %s" % (mutation, codes))
    check(report["eligible"], "%s control: not eligible: %s" % (mutation, report["verdicts"]))
    for peer_name, d in docs.items():
        check(not d["failed"], "%s control: %s failed %s" % (mutation, peer_name, d["failed"]))
    if control_verdict:
        for peer_name, d in docs.items():
            check(d["verdicts"][control_verdict]["status"] == "pass", "%s control: %s %s is %s" % (
                mutation, peer_name, control_verdict, d["verdicts"][control_verdict]))
    # mutated
    codes, report, ok, docs = run_pair(mutation, args, mutation, target)
    failed = set(docs[caught_at]["failed"])
    print("   failed: %s   exit statuses: %s   run %s" % (sorted(failed), codes, "ELIGIBLE" if report["eligible"] else "ineligible"))
    check(ok, "%s: the documents disagree with the rules or the summaries: %s" % (mutation, report["errors"]))
    check(must <= failed, "%s: not caught by %s (failed: %s)" % (mutation, sorted(must - failed), sorted(failed)))
    check(failed <= may, "%s: failed %s, which does not plausibly follow (allowed: %s)" % (mutation, sorted(failed - may), sorted(may)))
    check(not report["eligible"], "%s: the run is still eligible for goodput claims" % mutation)
    check(codes[caught_at] == 1, "%s: exit status of the peer that catches it is %s" % (mutation, codes[caught_at]))
    check(not docs[other]["failed"] and codes[other] == 0, "%s: the other peer failed %s (exit %s)" % (mutation, docs[other]["failed"], codes[other]))

print("run_mutations: %d failures" % len(failures))
sys.exit(1 if failures else 0)
