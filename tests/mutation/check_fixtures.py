#!/usr/bin/env python3
"""check_fixtures.py MDP_PEER: the verdicts on recorded runs.

The fixtures are verdict documents of real runs of mdp_peer (the first of each pair a clean 4 KiB run, the others
runs of a -Dmutations=true build with one mutation on: a leaked buffer per message, a stalled drain, a byte
corrupted after the checksum, a duplicate delivered). Each is valid against the generated schema, is
evaluated again by `mdp_peer --evaluate` (the rules are written once) to the verdicts that were recorded, and the
recorded series are judged as expected, also when the same run is seen slower or faster, when a clock steps, and
when the series is cut short. No timing is asserted: the verdicts are functions of counts and progress.
"""
import copy
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import verify_run  # noqa: E402

PEER = sys.argv[1]
FIXTURES = os.path.join(HERE, "fixtures")
SCHEMA = verify_run.load_schema()
failures = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


def load(name):
    with open(os.path.join(FIXTURES, name + ".json")) as f:
        return json.load(f)


def evaluate(doc):
    return verify_run.evaluate_again(doc, PEER)


def statuses(doc):
    return {n: v["status"] for n, v in doc["verdicts"].items()}


# fixture -> (the verdicts that failed, the run eligible for goodput claims)
EXPECTED = {
    "clean_receiver": ([], True),
    "clean_sender": ([], True),
    "leak_receiver": (["bounded_memory"], False),
    "stall_sender": (["loss_accounting", "eventual_completion"], False),
    "corrupt_receiver": (["integrity", "unique_delivery"], False),
    "dedup_receiver": (["unique_delivery"], False),
}

for name, (failed, eligible) in EXPECTED.items():
    doc = load(name)
    errs = verify_run.validate(doc, SCHEMA)
    check(not errs, "%s: schema: %s" % (name, errs[:3]))
    again = evaluate(doc)
    check(not verify_run.disagreements(doc, again), "%s: recorded verdicts differ from the rules: %s" % (name, verify_run.disagreements(doc, again)))
    check(sorted(again["failed"]) == sorted(failed), "%s: failed %s, expected %s" % (name, again["failed"], failed))
    check(again["eligible"] == eligible, "%s: eligible %s, expected %s" % (name, again["eligible"], eligible))

# the recorded series: a real run is bounded, a leaking one is not
clean, leak = load("clean_receiver"), load("leak_receiver")
check(statuses(clean)["bounded_memory"] == "pass" and statuses(clean)["clock_sane"] == "pass", "clean series passes")
check(len(clean["evidence"]["series"]) >= 9, "the clean series has enough samples for a fit")
check("grows" in evaluate(leak)["verdicts"]["bounded_memory"]["detail"], "the leak is found by the growth fit")
check(statuses(evaluate(load("stall_sender")))["bounded_memory"] == "unavailable", "a series too short for a fit claims nothing")


def retimed(doc, factor):
    """The same run at `factor` times the speed: every timestamp is stretched, the counts are not."""
    out = copy.deepcopy(doc)
    s = out["evidence"]["series"]
    m0, r0 = s[0]["mono_ns"], s[0]["real_ns"]
    for x in s:
        x["mono_ns"] = m0 + int((x["mono_ns"] - m0) * factor)
        x["real_ns"] = r0 + int((x["real_ns"] - r0) * factor)
    return out


for factor in (0.01, 0.1, 10, 1000):
    for name in ("clean_receiver", "leak_receiver", "clean_sender"):
        base = evaluate(load(name))
        other = evaluate(retimed(load(name), factor))
        check(statuses(base) == statuses(other), "%s at %sx the time: verdicts %s -> %s" % (name, factor, statuses(base), statuses(other)))

# a clock that steps is found, wherever it steps and in either direction
for where in (1, len(clean["evidence"]["series"]) // 2, len(clean["evidence"]["series"]) - 1):
    for delta in (3_600_000_000_000, -2_000_000_000):
        doc = copy.deepcopy(clean)
        for x in doc["evidence"]["series"][where:]:
            x["real_ns"] += delta
        res = evaluate(doc)
        check(res["verdicts"]["clock_sane"]["status"] == "fail" and res["failed"] == ["clock_sane"],
              "clock step %+d at sample %d: %s" % (delta, where, res["failed"]))
        check(not res["eligible"], "a clock step makes the run ineligible")
doc = copy.deepcopy(clean)
doc["evidence"]["series"][3]["mono_ns"] = doc["evidence"]["series"][2]["mono_ns"] - 1
check(evaluate(doc)["verdicts"]["clock_sane"]["status"] == "fail", "the monotonic clock going backwards is found")

# a series cut short, or without memory readings, is not a pass
doc = copy.deepcopy(clean)
doc["evidence"]["series"] = doc["evidence"]["series"][:5]
check(evaluate(doc)["verdicts"]["bounded_memory"]["status"] == "unavailable", "5 samples: bounded_memory unavailable")
doc = copy.deepcopy(clean)
doc["evidence"]["rss_available"] = False
check(evaluate(doc)["verdicts"]["bounded_memory"]["status"] == "unavailable", "no memory readings: unavailable")

# the hard limits of the memory: set below what the run used, or a queue above its limit
doc = copy.deepcopy(clean)
doc["evidence"]["rss_limit_bytes"] = 1 << 20
check(evaluate(doc)["verdicts"]["bounded_memory"]["status"] == "fail", "the hard limit of the resident memory")
doc = copy.deepcopy(clean)
doc["evidence"]["series"][4]["delivery_queue_length"] = doc["evidence"]["limit_rx_queue"] + 1
check(evaluate(doc)["verdicts"]["bounded_memory"]["status"] == "fail", "a queue above max_rx_queue")

# the schema refuses what is not a verdict document, and the checker refuses a document the rules disagree with
doc = copy.deepcopy(clean)
doc["verdicts"]["integrity"]["status"] = "maybe"
check(verify_run.validate(doc, SCHEMA), "an unknown status is refused by the schema")
doc = copy.deepcopy(clean)
del doc["evidence"]["rx_verified"]
check(verify_run.validate(doc, SCHEMA), "a missing evidence field is refused by the schema")
doc = copy.deepcopy(clean)
doc["verdict_schema"] = SCHEMA["x-schema-version"] + 1
check(verify_run.validate(doc, SCHEMA), "another schema version is refused")
doc = copy.deepcopy(clean)
doc["verdicts"]["bounded_memory"] = copy.deepcopy(leak["verdicts"]["bounded_memory"])
doc["failed"] = ["bounded_memory"]
doc["eligible"] = False
check(verify_run.disagreements(doc, evaluate(doc)), "a verdict the evidence does not support is found")

# the whole tool, on files
with_files = os.path.join(os.environ.get("TMPDIR", "/tmp"), "mdp_verdict_fixtures")
os.makedirs(with_files, exist_ok=True)
for name in ("clean_receiver", "clean_sender", "leak_receiver"):
    json.dump(load(name), open(os.path.join(with_files, name + ".json"), "w"))
tool = os.path.join(HERE, "..", "..", "tools", "verify_run.py")


def run_tool(*names):
    return subprocess.run([sys.executable, tool, "--peer", PEER] + [os.path.join(with_files, n + ".json") for n in names], capture_output=True, text=True)


r = run_tool("clean_sender", "clean_receiver")
check(r.returncode == 0 and "run ELIGIBLE" in r.stdout, "verify_run: a clean pair is eligible: %s %s" % (r.returncode, r.stdout[-200:]))
r = run_tool("clean_sender", "leak_receiver")
check(r.returncode == 1 and "run INELIGIBLE" in r.stdout and "bounded_memory fail" in r.stdout, "verify_run: a leaking pair is ineligible: %s" % r.returncode)
r = run_tool("clean_sender")
check(r.returncode == 1 and "run INELIGIBLE" in r.stdout, "verify_run: a sender alone cannot claim, nothing verified its messages (exit %d)" % r.returncode)

print("check_fixtures: %d failures" % len(failures))
sys.exit(1 if failures else 0)
