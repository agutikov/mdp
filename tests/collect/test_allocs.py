#!/usr/bin/env python3
"""test_allocs.py MDP_PEER LIB: the allocation counter, preloaded into a real mdp_peer.

Run only in a -Dcount_allocs=true build. Known answers: every message costs at least one allocation and the bytes
allocated cover the payload; two runs of different length give the per-message figure with the start-up cancelled.
"""
import sys
import tempfile
import unittest

import helpers
import allocs
import common
import run_collected

PEER, LIB = sys.argv[1], sys.argv[2]
sys.argv = sys.argv[:1] + sys.argv[3:]


def counted(count):
    work = tempfile.mkdtemp(prefix="mdp_collect_allocs_")
    args = ["--size", "4KiB", "--count", str(count), "--outstanding", "16"]
    results, codes = run_collected.run_pair(PEER, work, args, alloc_lib=LIB, perf=False)
    assert codes == [0, 0], codes
    return {proc.name: (summary, doc) for proc, summary, doc in results}


class Allocations(unittest.TestCase):
    def test_counts_and_marginal(self):
        small, large = counted(200), counted(1000)
        for name in ("sender", "receiver"):
            s_sum, s_doc = small[name]
            l_sum, l_doc = large[name]
            a, b = s_doc["allocations"], l_doc["allocations"]
            self.assertTrue(a["available"] and b["available"], "%s: %s %s" % (name, a, b))
            msgs = l_doc["derived"]["messages"]
            self.assertEqual(msgs, 1000)
            self.assertGreaterEqual(b["allocations"], msgs)
            self.assertGreaterEqual(b["allocated_bytes"], l_doc["derived"]["payload_bytes"])
            self.assertGreater(b["allocations"], a["allocations"])
            m = allocs.marginal(a, s_doc["derived"]["messages"], b, msgs)
            print("%s: %.2f allocations and %.0f bytes per message (whole life %.2f, %.0f)" % (
                name, m["allocations_per_message"], m["allocated_bytes_per_message"], b["allocations_per_message"],
                b["allocated_bytes_per_message"]))
            self.assertGreaterEqual(m["allocations_per_message"], 1.0)
            self.assertGreaterEqual(m["allocated_bytes_per_message"], 4096.0)

    def test_missing_counts_file_is_unavailable(self):
        r = allocs.read_counts("/nonexistent/counts")
        self.assertFalse(r["available"])
        self.assertNotIn("allocations", r)

    def test_marginal_needs_two_different_runs(self):
        ok = common.ok(allocations=10, allocated_bytes=100, deallocations=5)
        self.assertFalse(allocs.marginal(ok, 10, ok, 10)["available"])
        m = allocs.marginal(ok, 10, common.ok(allocations=50, allocated_bytes=900, deallocations=40), 20)
        self.assertEqual((m["allocations_per_message"], m["allocated_bytes_per_message"]), (4.0, 80.0))


if __name__ == "__main__":
    unittest.main()
