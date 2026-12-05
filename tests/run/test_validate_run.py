#!/usr/bin/env python3
"""The run record and its validator: the committed example of a real run validates; every kind of damage fails (an unknown
field or a missing one in any part, a wrong kind of value, a figure turned into a zero, a series that is not the record's,
verdicts that are not the peers' put together); the generated schema and its field documentation hold what the sources say."""
import copy
import csv
import importlib.util
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools", "collect"))
import fields  # noqa: E402
import gen_run_schema  # noqa: E402
import validate_run  # noqa: E402
import verify_run  # noqa: E402

EXAMPLE = os.path.join(ROOT, "tools", "collect", "example")


def read(path):
    with open(path) as f:
        return f.read()


SCHEMA = json.loads(read(os.path.join(ROOT, "docs", "run-schema.json")))
PEER_SCHEMA = json.loads(read(os.path.join(ROOT, "docs", "peer-summary-schema.json")))
RECORD = json.loads(read(os.path.join(EXAMPLE, "run.json")))
SERIES = read(os.path.join(EXAMPLE, "series.csv"))


def errors_of(record, series=SERIES):
    """The errors of a (changed) record and series written to a folder."""
    d = tempfile.mkdtemp(prefix="mdp_run_test_")
    try:
        with open(os.path.join(d, "run.json"), "w") as f:
            json.dump(record, f)
        with open(os.path.join(d, "series.csv"), "w") as f:
            f.write(series)
        return validate_run.validate(d)
    finally:
        shutil.rmtree(d)


def damaged(change):
    r = copy.deepcopy(RECORD)
    change(r)
    return errors_of(r)


class Valid(unittest.TestCase):
    def test_example_validates(self):
        self.assertEqual(validate_run.validate(EXAMPLE), [])
        self.assertEqual(validate_run.validate(os.path.join(EXAMPLE, "run.json")), [])

    def test_example_is_current(self):
        # the example carries the versions of every part of the schema in force
        self.assertEqual(RECORD["run_schema"], SCHEMA["x-schema-version"])
        self.assertEqual(RECORD["peers"][0]["summary"]["schema"], SCHEMA["x-parts"]["summary"])
        self.assertEqual(RECORD["peers"][0]["summary"]["stats"]["schema"], SCHEMA["x-parts"]["stats"])
        self.assertEqual(RECORD["peers"][0]["verdicts"]["verdict_schema"], SCHEMA["x-parts"]["verdicts"])
        self.assertEqual(RECORD["peers"][0]["collectors"]["collectors_version"], SCHEMA["x-parts"]["collectors"])
        self.assertEqual(RECORD["fingerprint"]["fingerprint_version"], SCHEMA["x-parts"]["fingerprint"])

    def test_no_collectors_is_an_unavailable_figure(self):
        r = copy.deepcopy(RECORD)
        r["peers"][0]["collectors"] = {"available": False, "reason": "no collectors were attached to this peer"}
        self.assertEqual(errors_of(r), [])
        # ... which needs its reason
        r["peers"][0]["collectors"] = {"available": False}
        self.assertTrue(errors_of(r))


class Damage(unittest.TestCase):
    """Each of these must fail, and say where."""

    def fails(self, change, where=None):
        errs = damaged(change)
        self.assertTrue(errs)
        if where:
            self.assertTrue(any(where in e for e in errs), "%s not in %s" % (where, errs[:3]))

    def test_unknown_fields(self):
        self.fails(lambda r: r.__setitem__("x", 1), "unknown field x")
        self.fails(lambda r: r["peers"][0].__setitem__("x", 1), "x")
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("x", 1), "summary")
        self.fails(lambda r: r["peers"][0]["summary"]["sources"][0].__setitem__("x", 1) if r["peers"][0]["summary"]["sources"]
                   else r["peers"][1]["summary"]["sources"][0].__setitem__("x", 1), "sources")
        self.fails(lambda r: r["peers"][0]["summary"]["stats"]["counters"].__setitem__("x", 1), "counters")
        self.fails(lambda r: r["peers"][0]["summary"]["stats"]["peers"][0]["gauges"].__setitem__("x", 1), "gauges")
        self.fails(lambda r: r["peers"][0]["verdicts"].__setitem__("x", 1), "verdicts")
        self.fails(lambda r: r["peers"][0]["verdicts"]["evidence"].__setitem__("x", 1), "evidence")
        self.fails(lambda r: r["peers"][0]["verdicts"]["evidence"]["series"][0].__setitem__("x", 1), "series")
        self.fails(lambda r: r["peers"][0]["collectors"].__setitem__("x", 1), "collectors")
        self.fails(lambda r: r["peers"][0]["collectors"]["process"].__setitem__("x", 1), "process")
        self.fails(lambda r: r["peers"][0]["collectors"]["process"]["threads"][0].__setitem__("x", 1), "threads")
        self.fails(lambda r: r["peers"][0]["collectors"]["kernel"]["udp"].__setitem__("x", 1), "udp")
        self.fails(lambda r: r["peers"][0]["collectors"]["derived"].__setitem__("x", 1), "derived")
        self.fails(lambda r: r["fingerprint"].__setitem__("x", 1), "fingerprint")
        self.fails(lambda r: r["fingerprint"]["cpu"].__setitem__("x", 1), "cpu")
        self.fails(lambda r: r["verdicts"].__setitem__("x", 1), "verdicts")
        self.fails(lambda r: r["series"].__setitem__("x", 1), "series")

    def test_missing_fields(self):
        for key in ("run_schema", "fingerprint", "peers", "verdicts", "series"):
            self.fails(lambda r, k=key: r.pop(k), "missing " + key)
        for key in ("name", "summary", "collectors", "verdicts"):
            self.fails(lambda r, k=key: r["peers"][0].pop(k), "missing " + key)
        # every field of the summary, of the statistics, of the verdicts and of the evidence
        for key in PEER_SCHEMA["required"]:
            self.fails(lambda r, k=key: r["peers"][0]["summary"].pop(k), "missing " + key)
        self.fails(lambda r: r["peers"][0]["summary"]["stats"].pop("counters"), "missing counters")
        self.fails(lambda r: r["peers"][0]["summary"]["stats"]["counters"].pop("tx_packets"), "missing tx_packets")
        for key in RECORD["peers"][0]["verdicts"]["evidence"]:
            self.fails(lambda r, k=key: r["peers"][0]["verdicts"]["evidence"].pop(k), "missing " + key)
        self.fails(lambda r: r["peers"][0]["verdicts"]["verdicts"].pop("integrity"), "missing integrity")
        for key in ("process", "sockets", "kernel", "perf", "allocations", "stability", "derived", "collectors_version"):
            self.fails(lambda r, k=key: r["peers"][0]["collectors"].pop(k), "missing " + key)
        for key in ("cpu_s", "threads", "series", "samples"):
            self.fails(lambda r, k=key: r["peers"][0]["collectors"]["process"].pop(k), "missing " + key)
        self.fails(lambda r: r["peers"][0]["collectors"]["perf"].pop("cycles"), "missing cycles")
        for key in RECORD["fingerprint"]:
            self.fails(lambda r, k=key: r["fingerprint"].pop(k), "missing " + key)
        self.fails(lambda r: r["fingerprint"]["cpu"].pop("model"), "missing model")
        self.fails(lambda r: r["verdicts"].pop("eligible"), "missing eligible")

    def test_bench_section(self):
        """The runner's section is optional, and strict when present: every key, every kind."""
        bench = {"run_id": "unoptimized.outstanding=64.r1.0123456789", "sweep": "s", "class": "reqresp", "variant": "unoptimized",
                 "parameter": "outstanding", "value": 64, "repeat": 1, "seed": 1, "labels": ["loopback"], "duration_s": 3.0, "warmup_s": 1.0,
                 "quick": None, "cpu_budget": 4, "cpus": "2,4,6,8", "placement": {"req": "2,4,6,8"}, "orientation_only": True,
                 "orientation_reasons": ["platform profile is balanced, not performance"],
                 "flags": [{"flag": "power_state", "category": "governor", "detail": "x"}], "eligible": False,
                 "environment_checks": [{"command": "c", "status": "held", "exit_code": 0}], "load_average": [0.1, 0.2, 0.3],
                 "busy_share_of_cpus": {"available": False, "reason": "no /proc/stat"}, "drivers": []}
        r = copy.deepcopy(RECORD)
        r["bench"] = copy.deepcopy(bench)
        self.assertEqual(errors_of(r), [])
        r["bench"]["quick"] = {"duration_s": 3.0, "warmup_s": 1.0, "repeats": 3}
        r["bench"]["reference_messages_per_s"] = 1234.5
        self.assertEqual(errors_of(r), [])
        self.fails(lambda r: r.__setitem__("bench", dict(bench, x=1)), "unknown field x")
        for key in bench:
            self.fails(lambda r, k=key: r.__setitem__("bench", {n: v for n, v in bench.items() if n != k}), key)
        self.fails(lambda r: r.__setitem__("bench", dict(bench, orientation_only="yes")), "expected boolean")
        self.fails(lambda r: r.__setitem__("bench", dict(bench, flags=[{"flag": "x"}])), "category")

    def test_optional_fields_may_be_absent(self):
        r = copy.deepcopy(RECORD)
        r["peers"][0]["collectors"]["process"].pop("cpu_share", None)
        self.assertEqual(errors_of(r), [])

    def test_wrong_kinds(self):
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("tx_messages", "2000"), "tx_messages")
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("tx_messages", -1), "minimum")
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("verify", 1), "verify")
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("msgs_per_s", None), "msgs_per_s")
        self.fails(lambda r: r["peers"][0]["summary"]["stats"]["counters"].__setitem__("tx_packets", 1.5), "tx_packets")
        self.fails(lambda r: r["peers"][0]["verdicts"]["verdicts"]["integrity"].__setitem__("status", "maybe"), "maybe")
        self.fails(lambda r: r.__setitem__("run_schema", 3), "run_schema")
        self.fails(lambda r: r["peers"][0]["summary"].__setitem__("schema", 99), "schema")
        self.fails(lambda r: r["peers"].clear(), "fewer than 1")
        self.fails(lambda r: r["series"].__setitem__("file", "other.csv"), "file")

    def test_a_missing_source_is_never_a_zero(self):
        # a figure that was not collected is an unavailable figure; a zero in its place is not one
        self.fails(lambda r: r["peers"][0]["collectors"].__setitem__("perf", 0), "perf")
        self.fails(lambda r: r["peers"][0]["collectors"]["perf"].__setitem__("cycles", 0), "cycles")
        self.fails(lambda r: r["peers"][0]["collectors"]["derived"].__setitem__("cycles_per_message", None), "cycles_per_message")
        self.fails(lambda r: r["peers"][0]["collectors"]["perf"].__setitem__(
            "cycles", {"available": False, "reason": "x", "value": 0}), "value")
        self.fails(lambda r: r["peers"][0]["collectors"]["perf"].__setitem__("cycles", {"available": False}), "reason")
        self.fails(lambda r: r["fingerprint"].__setitem__("git", {"available": False}), "reason")
        r = copy.deepcopy(RECORD)
        r["peers"][0]["collectors"]["derived"]["cycles_per_message"] = {"available": False, "reason": "no counter"}
        self.assertEqual(errors_of(r), [])


class Series(unittest.TestCase):
    def rows(self):
        return list(csv.reader(SERIES.splitlines()))

    def text(self, rows):
        return "\n".join(",".join(r) for r in rows) + "\n"

    def test_series_damage(self):
        rows = self.rows()
        names = [p["name"] for p in RECORD["peers"]]
        self.assertEqual(SERIES.splitlines()[0].split(",")[0], "run_peer")

        def fails(rows_, where):
            errs = errors_of(RECORD, self.text(rows_))
            self.assertTrue(any(where in e for e in errs), "%s not in %s" % (where, errs[:3]))

        fails(rows[:-1], "rows, run.json says")
        fails(rows + [rows[-1]], "rows, run.json says")
        fails([rows[0][1:]] + [r[1:] for r in rows[1:]], "header")
        fails([rows[0][:-1] + ["surprise"]] + rows[1:], "header")
        alien = [list(r) for r in rows]
        alien[1][0] = "nobody"
        fails(alien, "not a peer of the run")
        gone = [r for r in rows if r[0] != names[1]]
        self.assertLess(len(gone), len(rows))
        fails(gone, "no row of peer %s" % names[1])
        text = [list(r) for r in rows]
        i = next(k for k, r in enumerate(text) if k > 1 and r[0] == names[0] and r[3] == "instance" and int(r[2]) > 0)
        text[i][7] = "abc"
        fails(text, "not an integer")
        back = [list(r) for r in rows]
        last = max(k for k, r in enumerate(back) if k > 0 and r[0] == names[0])
        back[last][2] = "0"
        fails(back, "goes back")
        wrong = [list(r) for r in rows]
        wrong[1][1] = "999"
        fails(wrong, "schema version")
        short = [list(r) for r in rows]
        short[1] = short[1][:-1]
        fails(short, "cells")

    def test_series_file_missing(self):
        d = tempfile.mkdtemp(prefix="mdp_run_test_")
        try:
            shutil.copy(os.path.join(EXAMPLE, "run.json"), d)
            with self.assertRaises(OSError):
                validate_run.validate(d)
            self.assertEqual(validate_run.main.__name__, "main")
        finally:
            shutil.rmtree(d)


class Consistency(unittest.TestCase):
    def test_peers_and_verdicts(self):
        dup = lambda r: r["peers"][1].__setitem__("name", r["peers"][0]["name"])
        self.assertTrue(any("not unique" in e for e in damaged(dup)))
        flip = lambda r: r["verdicts"].__setitem__("eligible", not r["verdicts"]["eligible"])
        self.assertTrue(any("eligible" in e for e in damaged(flip)))

        def fail_one(r):
            r["verdicts"]["verdicts"]["integrity"] = "fail"
            r["verdicts"]["failed"] = ["integrity"]
            r["verdicts"]["eligible"] = False
        self.assertTrue(any("put together" in e for e in damaged(fail_one)))
        self.assertTrue(any("failed" in e for e in damaged(lambda r: r["verdicts"].__setitem__("failed", ["clock_sane"]))))

    def test_summary_says_what_the_verdicts_say(self):
        self.assertTrue(any("exit status" in e for e in damaged(lambda r: r["peers"][0]["summary"].__setitem__("exit_status", 1))))
        self.assertTrue(any("rx_verified" in e for e in damaged(lambda r: r["peers"][0]["summary"].__setitem__("rx_verified", 1))))
        self.assertTrue(any("goodput" in e or "verification_clean" in e for e in damaged(
            lambda r: r["peers"][0]["summary"].__setitem__("verification_clean", False))))

    def test_collectors_agree_on_memory(self):
        def small_peak(r):  # a peak far below the series, by more than the kernel's counting error of any host this suite runs on (next test)
            r["peers"][0]["collectors"]["process"]["rss_peak_bytes"] = 1000
            r["peers"][0]["verdicts"]["evidence"]["series"][0]["rss_bytes"] += 1 << 30
        self.assertTrue(any("resident" in e for e in damaged(small_peak)))

    def test_memory_readings_may_differ_by_the_kernels_counting_error(self):
        """The peer reads /proc/self/statm, the collectors VmHWM of /proc/<pid>/status; the kernel's per-CPU counts make the two differ by up to CPUs x batch pages
        with nothing wrong (a peak 156 pages under the series maximum of a 24 MiB process was refused), a peak further off is still a disagreement."""
        import unittest.mock
        self.assertEqual(verify_run.counting_error(32), 32 * 64 * 4096)
        self.assertEqual(verify_run.counting_error(4), 4 * 32 * 4096)
        seen = max(x["rss_bytes"] for x in RECORD["peers"][0]["verdicts"]["evidence"]["series"])

        def peak_at(delta):
            return lambda r: r["peers"][0]["collectors"]["process"].__setitem__("rss_peak_bytes", seen - delta)
        counting_error = verify_run.counting_error

        def on_host_of(cpus):
            return unittest.mock.patch.object(verify_run, "counting_error", lambda n=None: counting_error(cpus))
        with on_host_of(32):
            self.assertFalse(any("resident" in e for e in damaged(peak_at(156 * 4096))))
            self.assertFalse(any("resident" in e for e in damaged(peak_at(2727936))))
        with on_host_of(4):  # the same figures on a host whose counting error is 512 KiB: a disagreement
            self.assertTrue(any("resident" in e for e in damaged(peak_at(2727936))))
            self.assertFalse(any("resident" in e for e in damaged(peak_at(counting_error(4) + int(0.01 * seen)))))
            self.assertTrue(any("resident" in e for e in damaged(peak_at(counting_error(4) + int(0.03 * seen)))))


class Documentation(unittest.TestCase):
    """The field tables are generated from the sources: units, definitions and the one-host flag."""

    def test_every_summary_field_has_a_unit(self):
        props = SCHEMA["$defs"]["summary"]["properties"]
        for name in PEER_SCHEMA["x-csv-columns"]:
            self.assertTrue(props[name]["x-unit"], name)
        self.assertEqual(props["stats"]["$ref"], "#/$defs/stats")  # strict inside the record

    def test_one_way_times_are_flagged(self):
        props = SCHEMA["$defs"]["summary"]["properties"]
        flagged = sorted(n for n, p in props.items() if p.get("x-one-host-only"))
        self.assertEqual(flagged, sorted(n for n in props if n.startswith("oneway_")))
        self.assertEqual(len(flagged), 8)
        for n in flagged:
            self.assertIn("one host only", read(os.path.join(ROOT, "docs", "peer-summary.md")).split("`%s`" % n)[1].split("\n")[0])

    def test_definitions_resolve(self):
        pages = os.path.join(ROOT, "docs", "metrics")
        seen = 0
        for part in (SCHEMA["$defs"]["summary"]["properties"], SCHEMA["x-series-column-docs"]):
            for n, p in part.items():
                for link in p.get("x-definition", []) if "x-definition" in p else p.get("definition", []):
                    page, anchor = link.split("#")
                    self.assertTrue(page.startswith("metrics/"), n)
                    text = read(os.path.join(pages, page[len("metrics/"):]))
                    self.assertIn("### `%s`" % anchor, text, n)
                    seen += 1
        self.assertGreater(seen, 100)

    def test_every_column_and_key_is_documented(self):
        for n in SCHEMA["x-series-columns"]:
            d = SCHEMA["x-series-column-docs"][n]
            self.assertTrue(d["unit"] and d["description"], n)
        md = read(os.path.join(ROOT, "docs", "run-record.md"))
        for n in SCHEMA["x-series-columns"]:
            self.assertIn("| `%s` |" % n, md)
        for key in fields.layout_keys(fields.COLLECTORS):
            self.assertRegex(md, r"`[\w.\[\]<>]*\b%s`" % key, key)
        for key in fields.layout_keys(fields.FINGERPRINT):
            self.assertRegex(md, r"`[\w.\[\]<>]*\b%s`" % key, key)

    def test_undocumented_things_fail_the_generator(self):
        peer = gen_run_schema.load("gen_peer_schema")
        text = open(peer.HEADER).read()
        with self.assertRaises(SystemExit):
            peer.fields(text.replace('X(tx_messages, u, "messages"', 'X(tx_messages, u, "widgets"'))
        with self.assertRaises(SystemExit):
            peer.fields(text.replace('"Time from building a message to its receipt (same host clock only),", "one_host")',
                                     '"Time from building a message to its receipt (same host clock only),", "elsewhere")'))
        with self.assertRaises(SystemExit):
            gen_run_schema.stats_unit("a_counter_nobody_classified")
        # a key of a layout without a unit and meaning
        docs = gen_run_schema.Docs({}, {})
        with self.assertRaises(SystemExit):
            docs.of("pid", "collectors.process")


class MetricsTable(unittest.TestCase):
    """tools/metrics_table.py reads every metric of the catalogue from a peer of a run record: the committed example gives a
    line for each, and a figure the collectors could not take is printed as unavailable with its reason, not as a number."""

    def run_table(self, peer, run_dir=EXAMPLE):
        import subprocess
        p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "metrics_table.py"), run_dir, "--peer", peer],
                           capture_output=True, text=True, check=True)
        return p.stdout.splitlines()

    def test_every_metric_has_a_line(self):
        index = read(os.path.join(ROOT, "docs", "metrics", "README.md"))
        metrics = re.findall(r"^\| \[`(\w+)`\]", index, re.M)
        self.assertGreater(len(metrics), 60)
        for peer in ("sender", "receiver"):
            lines = self.run_table(peer)
            for m in metrics:
                self.assertTrue(any(re.match(r"\d\d %s( |:)" % m, line) for line in lines), "%s at %s" % (m, peer))
            self.assertFalse([line for line in lines if "not in this run" in line], peer)

    def test_unavailable_is_not_a_number(self):
        lines = self.run_table("sender")
        alloc = [line for line in lines if line.startswith("08 allocations")][0]
        self.assertIn("unavailable (", alloc)
        self.assertNotIn("allocations=0", alloc)


if __name__ == "__main__":
    unittest.main()
