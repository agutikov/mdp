#!/usr/bin/env python3
"""test_pair.py MDP_PEER: the collectors against a real pair of mdp_peer on loopback.

Every section is present and either collected or unavailable with a reason; the keys are all registered; the merged
document is the peer's summary plus "collectors"; the report prints.
"""
import csv
import json
import os
import sys
import tempfile
import unittest

import helpers
import collect
import common
import fields
import run_collected

PEER = sys.argv.pop(1) if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else None


@unittest.skipUnless(PEER, "no mdp_peer given")
class Pair(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        work = tempfile.mkdtemp(prefix="mdp_collect_pair_")
        rx_args = []
        args = ["--pattern", "reqresp", "--size", "4KiB", "--count", "3000", "--outstanding", "8"]
        if any(("/%s/" % d) in os.path.abspath(PEER) for d in ("asan", "tsan")):
            # a sanitizer build holds freed memory back and keeps shadow memory: its resident memory grows with the messages
            # handled, which the memory verdict must not read as a leak
            args += ["--rss-slack", "1GiB"]
            rx_args = ["--rss-slack", "1GiB"]
        cls.results, cls.codes = run_collected.run_pair(PEER, work, args, rx_args)

    def test_runs_clean(self):
        self.assertEqual(self.codes, [0, 0])

    def test_documents(self):
        for name, summary, doc in self.results:
            self.assertEqual(fields.unregistered(doc), set(), name)
            for sec in ("process", "sockets", "kernel", "perf", "allocations", "stability", "derived"):
                self.assertIn(sec, doc)
            proc = doc["process"]
            self.assertTrue(proc["available"], name)
            names = {t["name"] for t in proc["threads"]}
            # the threads that live as long as the process (the generator thread may end between two samples)
            self.assertTrue({"mdp-send", "mdp-recv", "peer-rx"} <= names, "%s: %s" % (name, names))
            self.assertGreater(proc["cpu_s"], 0)
            self.assertGreater(proc["rss_peak_bytes"], 0)
            self.assertGreater(proc["voluntary_ctxt_switches"], 0)
            self.assertTrue(doc["sockets"]["available"])
            self.assertEqual(doc["sockets"]["drops"], 0)  # a small run: the socket buffer did not overflow
            # hardware counters: collected, or unavailable with the reason (and the command for the owner when it is the sysctl)
            perf = doc["perf"]
            self.assertTrue(perf["available"] or perf["reason"])
            if perf["available"]:
                self.assertGreater(perf["cycles"]["value"], 0)
            else:
                self.assertFalse(doc["derived"]["cycles_per_message"]["available"])
            # nothing preloaded: the allocation count is unavailable, not 0
            self.assertFalse(doc["allocations"]["available"])
            self.assertTrue(doc["stability"]["available"])
            self.assertTrue(doc["kernel"]["udp"]["available"])
            self.assertGreaterEqual(doc["kernel"]["udp"]["out_datagrams"], summary["stats"]["counters"]["tx_packets"])

    def test_merge_and_report(self):
        name, summary, doc = self.results[0]
        merged = collect.merge(summary, doc)
        self.assertEqual({k: v for k, v in merged.items() if k != "collectors"}, summary)
        self.assertEqual(merged["collectors"], doc)
        json.dumps(merged)
        fp = {"label": "test"}
        text = run_collected.report(self.results, fp)
        self.assertIn("thread mdp-recv", text)
        self.assertIn("host counters over the run", text)


if __name__ == "__main__":
    unittest.main()
