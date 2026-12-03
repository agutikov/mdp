#!/usr/bin/env python3
"""Pure figures: rate variance and stalls with known answers, derived metrics, the field registry, the unavailable rule."""
import unittest

import helpers  # noqa: F401
import common
import derived
import fields
import metric_checks as mc
import series


def rows(tx, rx=None, pending=None, step_ms=100):
    rx = rx or tx
    pending = pending or [0] * len(tx)
    return [{"scope": "instance", "t_ms": str(i * step_ms), "tx_packets": str(a), "rx_packets": str(b),
             "messages_delivered": str(b), "pending_transmissions": str(p)} for i, (a, b, p) in enumerate(zip(tx, rx, pending))]


class Stability(unittest.TestCase):
    def test_constant_rate_has_no_variance(self):
        st = series.stability(rows([0, 100, 200, 300, 400]))
        self.assertEqual(st["intervals"], 4)
        self.assertEqual(st["tx_packets_cv"], 0.0)

    def test_alternating_rate(self):
        # deltas 100, 300, 100, 300 per 0.1 s: rates 1000, 3000, ...; mean 2000, population sd 1000: CV 0.5
        st = series.stability(rows([0, 100, 400, 500, 800]))
        self.assertAlmostEqual(st["tx_packets_cv"], 0.5)

    def test_stalls(self):
        # no progress in intervals 2 and 3 (consecutive) and 5, pending throughout; interval 4 has progress
        tx = [0, 10, 10, 10, 20, 20]
        st = series.stability(rows(tx, pending=[5, 5, 5, 5, 5, 5]))
        self.assertEqual(st["stall_intervals"], 3)
        self.assertAlmostEqual(st["longest_stall_ms"], 200.0)

    def test_no_work_pending_is_not_a_stall(self):
        st = series.stability(rows([0, 10, 10, 10, 20], pending=[0, 0, 0, 0, 0]))
        self.assertEqual(st["stall_intervals"], 0)
        self.assertEqual(st["longest_stall_ms"], 0.0)

    def test_unusable_series_has_no_figures(self):
        self.assertFalse(series.stability(rows([0, 1]))["available"])
        bad = rows([0, 5, 3, 9])
        st = series.stability(bad)
        self.assertFalse(st["tx_packets_cv"]["available"])  # a counter that goes backwards has no variance
        flat = series.stability(rows([0, 0, 0, 0]))
        self.assertFalse(flat["tx_packets_cv"]["available"])  # nothing advanced: no CV, not 0
        stuck = rows([0, 1, 2])
        stuck[2]["t_ms"] = "100"
        self.assertFalse(series.stability(stuck)["available"])


class Derived(unittest.TestCase):
    summary = {"tx_messages": 600, "rx_verified": 400, "tx_payload_bytes": 600 * 4096, "rx_verified_bytes": 400 * 4096,
               "cpu_ns_per_msg": 20000.0, "window_basis": "count",
               "stats": {"io": {"sendmmsg_calls": 10, "sendmmsg_datagrams": 100, "recvmmsg_calls": 0, "recvmmsg_datagrams": 0}}}

    def perf(self):
        return common.ok(scope="user", cycles=common.ok(value=5_000_000), instructions=common.ok(value=9_000_000),
                         cache_misses=common.unavailable("not supported"))

    def test_known_answers(self):
        d = derived.derive(self.summary, self.perf())
        self.assertEqual(d["messages"], 1000)
        self.assertAlmostEqual(d["messages_per_cpu_s"], 50000.0)
        self.assertAlmostEqual(d["cycles_per_message"], 5000.0)
        self.assertAlmostEqual(d["cycles_per_payload_byte"], 5_000_000 / (1000 * 4096))
        self.assertAlmostEqual(d["instructions_per_message"], 9000.0)
        self.assertAlmostEqual(d["instructions_per_cycle"], 1.8)
        self.assertEqual(d["sendmmsg_datagrams_per_call"], 10.0)
        self.assertFalse(d["recvmmsg_datagrams_per_call"]["available"])  # no call: not 0

    def test_without_counters_nothing_is_zero(self):
        d = derived.derive(self.summary, common.unavailable("perf not found in PATH"))
        for k in ("cycles_per_message", "cycles_per_payload_byte", "instructions_per_message", "instructions_per_cycle"):
            self.assertFalse(d[k]["available"], k)
            self.assertIn("perf not found", d[k]["reason"])

    def test_no_cpu_figure(self):
        s = dict(self.summary, cpu_ns_per_msg=0)
        self.assertFalse(derived.derive(s, common.unavailable("x"))["messages_per_cpu_s"]["available"])


class Registry(unittest.TestCase):
    def test_unregistered_keys_are_found(self):
        self.assertEqual(fields.unregistered({"process": {"available": True, "cpu_s": 1.0, "cpu_by_thread_name_s": {"mdp-send": 1}}}), set())
        self.assertEqual(fields.unregistered({"process": {"nonsense_key": 1}}), {"nonsense_key"})

    def test_every_field_has_unit_and_text(self):
        for k, (unit, text) in list(fields.FIELDS.items()) + list(fields.FINGERPRINT_FIELDS.items()):
            self.assertTrue(unit and text, k)

    def test_layouts_name_registered_keys(self):
        self.assertEqual(fields.layout_keys(fields.COLLECTORS) - set(fields.FIELDS), set())
        self.assertEqual(fields.layout_keys(fields.FINGERPRINT) - set(fields.FINGERPRINT_FIELDS) - {"available", "reason"}, set())


class Examples(unittest.TestCase):
    """The committed example of a run (tools/collect/example) validates against the schema and stays in step with the registry and the rules."""

    def test_examples(self):
        import json
        import os
        import validate_run
        d = os.path.join(helpers.COLLECT, "example")
        self.assertEqual(validate_run.validate(d), [])
        with open(os.path.join(d, "run.json")) as f:
            record = json.load(f)
        self.assertTrue(record["fingerprint"]["label"].startswith(("orientation only", "measurement host")))
        for p in record["peers"]:
            self.assertEqual(fields.unregistered(p["collectors"]), set(), p["name"])
            self.assertEqual(mc.collected_unavailable_is_not_zero({"peers": [{"name": p["name"], "collected": p["collectors"]}]}), [])


class UnavailableRule(unittest.TestCase):
    """The check that an unavailable figure carries no value: it must catch a zero."""

    def run_of(self, doc):
        return {"peers": [{"name": "p", "collected": doc}]}

    def doc(self):
        return {"derived": {"cycles_per_message": common.unavailable("perf not found in PATH")}, "perf": common.unavailable("perf not found"),
                "allocations": common.unavailable("not preloaded"), "process": common.ok(cpu_s=1.0)}

    def test_good(self):
        self.assertEqual(mc.collected_unavailable_is_not_zero(self.run_of(self.doc())), [])

    def test_zero_with_unavailable(self):
        d = self.doc()
        d["perf"]["cycles"] = 0  # a value on an unavailable figure
        self.assertTrue(mc.collected_unavailable_is_not_zero(self.run_of(d)))

    def test_number_derived_from_unavailable(self):
        d = self.doc()
        d["derived"]["cycles_per_message"] = 0.0
        self.assertTrue(mc.collected_unavailable_is_not_zero(self.run_of(d)))

    def test_no_reason(self):
        d = self.doc()
        del d["perf"]["reason"]
        self.assertTrue(mc.collected_unavailable_is_not_zero(self.run_of(d)))


if __name__ == "__main__":
    unittest.main()
