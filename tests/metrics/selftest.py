#!/usr/bin/env python3
"""selftest.py: every invariant check of metric_checks.py fails when its definition is violated.

The fixtures are real runs of mdp_peer (captured by `run_metrics.py MDP_PEER --capture DIR`). Each
check is applied to the unchanged fixtures (it must pass, or not apply), and then to copies in
which one counter or field is broken the way a defect would break it (it must fail). The checks of
metrics that are not exported yet are pure predicates: each is given an example that satisfies the
definition and one that violates it. A check without a mutation or a case fails this test.
"""
import copy
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "collect"))
import common as collect_common  # noqa: E402
import derived as collect_derived  # noqa: E402
import metric_checks as mc  # noqa: E402

FIXTURES = {}
for name in sorted(os.listdir(os.path.join(HERE, "fixtures"))):
    if name.endswith(".json"):
        with open(os.path.join(HERE, "fixtures", name)) as f:
            FIXTURES[name[:-5]] = json.load(f)


def peer(run, name):
    return next(p for p in run["peers"] if p["name"] == name)


def counters(run, name="sender"):
    return mc.C(peer(run, name))


def summ(run, name="sender"):
    return peer(run, name)["s"]


def bump(d, key, by=1):
    d[key] += by


def swap(d, a, b):
    d[a], d[b] = d[b], d[a]


def set_(d, key, value):
    d[key] = value


def lib(run, name="sender"):
    return peer(run, name)["s"]["stats"]


def bump_in(d, path, by=1):
    for k in path[:-1]:
        d = d[k]
    d[path[-1]] += by


def instance_not_sum_of_peers(run):
    # a sum that keeps confirm = queue_wait + network at the instance, but is not the sum of the peers
    bump_in(lib(run), ("latency", "queue_wait", "sum_ns"), 1000)
    bump_in(lib(run), ("latency", "confirm", "sum_ns"), 1000)


def break_series(run):
    rows = [r for r in peer(run, "receiver")["series"] if r["scope"] == "instance"]
    rows[2]["tx_packets"] = "0"


def unequal_sources(run):
    summ(run, "receiver")["sources"][0]["received"] -= 20


def col(run, name="sender"):
    return peer(run, name)["collected"]


def with_counters(run, name="sender"):
    """Give the process hardware counters (the fixture may come from a host that has none), consistent with the summary."""
    c = col(run, name)
    c["perf"] = collect_common.ok(scope="user", cycles=collect_common.ok(value=5_000_000, running_percent=100.0),
                                  instructions=collect_common.ok(value=9_000_000, running_percent=100.0),
                                  cache_misses=collect_common.unavailable("not supported"))
    c["derived"] = collect_derived.derive(summ(run, name), c["perf"])


def break_derived(key, factor):
    def f(run):
        with_counters(run)
        col(run)["derived"][key] *= factor
    return f


def drop_unavailable_reason(run):
    del col(run)["allocations"]["reason"]


def a_number_from_nothing(run):
    col(run)["perf"] = collect_common.unavailable("perf not found in PATH")
    col(run)["derived"]["cycles_per_message"] = 5.0


def set_drops(run):
    s = col(run, "receiver")["sockets"]
    s["sockets"][0]["drops"] = 10 ** 6
    s["drops"] = 10 ** 6


def host_udp(key, value):
    def f(run):
        col(run)["kernel"]["udp"][key] = value
    return f


def all_switches_zero(run):
    p = col(run)["process"]
    for k in ("voluntary_ctxt_switches", "involuntary_ctxt_switches"):
        p[k] = 0
        for t in p["threads"]:
            t[k] = 0


def thread_backwards(run):
    p = col(run)["process"]
    tid = str(p["threads"][0]["tid"])
    rows = [r for r in p["series"] if tid in r["threads"]]
    rows[0]["threads"][tid] = 50.0
    rows[-1]["threads"][tid] = 1.0


def rename_thread(run):
    for t in col(run)["process"]["threads"]:
        if t["name"] == "mdp-recv":
            t["name"] = "other"


def process_series_backwards(run):
    rows = col(run)["process"]["series"]
    rows[1]["cpu_s"], rows[0]["cpu_s"] = 1.0, 2.0


def first_sample_above_peak(run):
    p = col(run)["process"]
    p["series"][0]["rss_bytes"] = p["rss_peak_bytes"] + 1


# check id -> (fixture, [(what is broken, function applied to a copy of the run)])
MUTATIONS = {
    "packet_classes_sum": ("uni_4k", [("tx_data_packets one too many", lambda r: bump(counters(r), "tx_data_packets")),
                                      ("a malformed datagram not counted in its reason", lambda r: bump(counters(r, "receiver"), "rx_malformed_packets"))]),
    "rate_matches_counts": ("uni_4k", [("rate above the count", lambda r: summ(r, "receiver").__setitem__("msgs_per_s", summ(r, "receiver")["msgs_per_s"] * 1.5)),
                                       ("gigabits not 8 x gigabytes", lambda r: summ(r, "receiver").__setitem__("payload_gbit_per_s", summ(r, "receiver")["payload_gbit_per_s"] * 2))]),
    "goodput_label_conditions": ("uni_4k", [("goodput with a verification failure", lambda r: (set_(summ(r, "receiver"), "verification_clean", False))),
                                            ("wire rate although every condition holds", lambda r: set_(summ(r, "receiver"), "primary_label", "wire rate"))]),
    "delivered_le_sent": ("uni_4k", [("more messages verified than sent", lambda r: bump(summ(r, "receiver"), "rx_verified", 1000)),
                                     ("more delivered confirmations than received ones", lambda r: bump(counters(r), "messages_confirmed_delivered", 5000))]),
    "verdicts_consistent": ("uni_4k", [
        ("a failed verdict with exit status 0", lambda r: (set_(peer(r, "receiver")["verdicts"]["verdicts"]["integrity"], "status", "fail"),
                                                           set_(peer(r, "receiver")["verdicts"], "failed", ["integrity"]))),
        ("a failure text that is not the verdicts' details", lambda r: set_(summ(r, "receiver"), "failure", "something else")),
        ("a failed list that is not the failing verdicts", lambda r: set_(peer(r, "receiver")["verdicts"], "failed", ["clock_sane"])),
        ("evidence that differs from the summary", lambda r: bump(peer(r, "receiver")["verdicts"]["evidence"], "rx_verified")),
        ("goodput label on an ineligible run", lambda r: set_(peer(r, "receiver")["verdicts"], "eligible", False)),
        ("evidence that differs from the library", lambda r: bump(peer(r, "sender")["verdicts"]["evidence"], "lib_confirmed_received"))]),
    "exactly_once": ("uni_4k", [("duplicates in a clean run", lambda r: set_(summ(r, "receiver"), "rx_duplicates", 3))]),
    "latency_histogram_consistent": ("reqresp_4k", [("a latency sample not counted", lambda r: bump(summ(r, "sender"), "rtt_count")),
                                                    ("a latency above the run", lambda r: set_(summ(r, "sender"), "rtt_us_max", 1e12))]),
    "percentiles_monotone": ("reqresp_4k", [("p50 above p99", lambda r: swap(summ(r, "sender"), "rtt_us_p50", "rtt_us_p99"))]),
    "schedule_lag_consistent": ("open_loop", [("late sends without a lag", lambda r: (set_(summ(r, "sender"), "late_sends", 5), set_(summ(r, "sender"), "schedule_lag_max_us", 10))),
                                              ("more late sends than sends", lambda r: set_(summ(r, "sender"), "late_sends", 10**9))]),
    "intended_latency_not_below": ("open_loop_reqresp", [
        ("intended confirmation maximum below the plain one", lambda r: set_(summ(r), "confirm_intended_us_max", 0.0)),
        ("a request without an intended time", lambda r: bump(summ(r), "rtt_intended_count", -1)),
        ("intended latency in a closed loop", lambda r: set_(summ(r), "mode", "closed_loop"))]),
    "library_latency_consistent": ("uni_4k", [
        ("a confirmed message not timed", lambda r: bump_in(lib(r), ("latency", "confirm", "count"), -1)),
        ("confirm is not queue_wait plus network", lambda r: bump_in(lib(r), ("latency", "confirm", "sum_ns"), 5000)),
        ("confirm percentiles below those of the network part", lambda r: set_(lib(r)["latency"]["confirm"], "p50_ns", 0)),
        ("percentiles not ordered", lambda r: swap(lib(r)["latency"]["confirm"], "p50_ns", "p99_ns")),
        ("a received message not timed", lambda r: bump_in(lib(r, "receiver"), ("latency", "receive_wait", "count"), -1)),
        ("the instance is not the sum of its peers", instance_not_sum_of_peers),
        ("timing off, a summary not zero", lambda r: set_(lib(r), "latency_histograms", False)),
        ("the trace misses an outcome", lambda r: bump_in(lib(r), ("trace", "records"), -1)),
        ("overwritten records miscounted", lambda r: bump_in(lib(r), ("trace", "overwritten"), 1))]),
    "wire_conservation": ("uni_4k", [("more data datagrams received than sent", lambda r: bump(counters(r, "receiver"), "rx_data_packets")),
                                     ("a data datagram lost without faults", lambda r: bump(counters(r), "tx_data_packets"))]),
    "retransmission_counters_ordered": ("uni_4k", [("more retransmissions than data datagrams", lambda r: set_(counters(r), "retransmissions_data", counters(r)["tx_data_packets"] + 1))]),
    "message_conservation": ("uni_4k", [("a message neither confirmed nor given up", lambda r: bump(summ(r, "sender"), "tx_confirmed", -1))]),
    "given_up_is_not_clean": ("uni_4k", [("a message given up in a clean run", lambda r: set_(summ(r, "sender"), "tx_timed_out", 1))]),
    "receive_side_counters_bounded": ("uni_4k", [("more duplicates than datagrams", lambda r: set_(counters(r, "receiver"), "duplicates_dropped", counters(r, "receiver")["rx_data_packets"] + 1))]),
    "overhead_decomposition": ("uni_4k", [("heartbeat bytes that are not in the total", lambda r: bump(counters(r), "tx_heartbeat_bytes", 7))]),
    "payload_bytes_identity": ("uni_4k", [("one payload byte too few sent", lambda r: bump(summ(r, "sender"), "tx_payload_bytes", -1))]),
    "retransmitted_share_peer_field": ("drop_4k", [("a share that is not the library's", lambda r: set_(summ(r), "retransmitted_bytes_share", summ(r)["retransmitted_bytes_share"] * 0.5)),
                                                    ("the share of the bytes that left the filter", lambda r: set_(summ(r), "retransmitted_bytes_share", 0.0)),
                                                    ("retransmitted bytes not counted", lambda r: set_(counters(r), "tx_decided_retransmission_bytes", 0))]),
    "decided_counters_consistent": ("drop_4k", [("a dropped datagram not counted as decided", lambda r: bump(counters(r), "tx_decided_packets", -1)),
                                                 ("more retransmissions decided than datagrams", lambda r: set_(counters(r), "tx_decided_retransmission_packets", counters(r)["tx_decided_packets"] + 1))]),
    "cpu_threads_le_process": ("uni_4k", [("a thread above the process", lambda r: set_(summ(r, "sender"), "cpu_recv_thread_s", 100.0))]),
    "reassembly_within_limit": ("large_drop", [("peak above the limit", lambda r: set_(summ(r, "receiver"), "reassembly_bytes_peak", 16 * 1024 * 1024 + 1))]),
    "cpu_per_msg_per_byte": ("uni_4k", [("per message figure doubled", lambda r: summ(r, "sender").__setitem__("cpu_ns_per_msg", summ(r, "sender")["cpu_ns_per_msg"] * 2))]),
    "cpu_per_message_handled": ("reqresp_4k", [
        ("the responder leaves its responses out of the count (the figure doubles)", lambda r: set_(summ(r, "receiver"), "cpu_ns_per_msg", summ(r, "receiver")["cpu_ns_per_msg"] * 2)),
        ("the figure is a quarter", lambda r: set_(summ(r, "sender"), "cpu_ns_per_msg", summ(r, "sender")["cpu_ns_per_msg"] / 4))]),
    "batch_counters_consistent": ("uni_4k", [("a datagram sent outside sendmmsg", lambda r: bump(mc.IO(peer(r, "sender")), "sendmmsg_datagrams")),
                                             ("more calls than datagrams", lambda r: set_(mc.IO(peer(r, "sender")), "sendmmsg_calls", mc.IO(peer(r, "sender"))["sendmmsg_datagrams"] + 1))]),
    "timeseries_conservation": ("uni_4k", [("a counter that goes backwards", break_series)]),
    "fairness_jain_bounds": ("three_to_one", [("one source starved", unequal_sources)]),
    "gauges_sum_over_peers": ("uni_4k", [("instance gauge not the sum", lambda r: bump(peer(r, "sender")["s"]["stats"]["gauges"], "pending_transmissions"))]),
    "drained_gauges_zero": ("uni_4k", [("a queued message after the drain", lambda r: set_(peer(r, "receiver")["s"]["stats"]["gauges"], "delivery_queue_length", 3)),
                                       ]),
    "retransmission_latency_bound": ("drop_4k", [
        ("latencies below the timeout", lambda r: set_(lib(r)["recovery"]["retransmission_latency"], "sum_ns", 1000)),
        ("a retransmission without a sample", lambda r: bump_in(lib(r), ("recovery", "retransmission_latency", "count"), -1)),
        ("a median below the timeout", lambda r: set_(lib(r)["recovery"]["retransmission_latency"], "p50_ns", 1)),
        ("a latency above the run", lambda r: set_(lib(r)["recovery"]["retransmission_latency"], "max_ns", 10**15))]),
    "retry_count_conservation": ("drop_4k", [
        ("a message without a retry sample", lambda r: bump_in(lib(r), ("recovery", "retry_count", "count"), -1)),
        ("a retry that is not a retransmission", lambda r: bump_in(lib(r), ("recovery", "retry_count", "sum"), 1)),
        ("block retries above those of the messages", lambda r: set_(lib(r)["recovery"]["block_retry_count"], "sum", 10**6)),
        ("percentiles not ordered", lambda r: swap(lib(r)["recovery"]["retry_count"], "p50", "max"))]),
    "recovery_time_bounds": ("drop_4k", [
        ("recovery shorter than the timeout", lambda r: set_(lib(r)["recovery"]["recovery_time"], "sum_ns", 1)),
        ("an episode without a retransmission", lambda r: bump_in(lib(r, "receiver"), ("recovery", "recovery_time", "count"), 1)),
        ("a recovery longer than the run", lambda r: set_(lib(r)["recovery"]["recovery_time"], "max_ns", 10**15))]),
    "reorder_distance_consistent": ("script_reorder", [
        ("a reordered message without a distance", lambda r: bump_in(lib(r, "receiver"), ("recovery", "reorder_distance", "count"), -1)),
        ("a distance of 0", lambda r: set_(lib(r, "receiver")["recovery"]["reorder_distance"], "sum", 1))]),
    "late_copies_bounded": ("drop_4k", [("more late copies than anything resent or copied", lambda r: set_(counters(r, "receiver"), "duplicates_dropped", 10**6))]),
    "library_message_conservation": ("uni_4k", [
        ("a message neither confirmed nor pending", lambda r: bump(counters(r), "messages_confirmed_received", -1)),
        ("a confirmed message the application never got", lambda r: bump(counters(r, "receiver"), "messages_delivered", -1))]),
    "request_recovery_time": ("script_outage_reqresp", [
        ("a request that completed before the last drop", lambda r: set_(summ(r), "request_recovery_ms", -5.0)),
        ("a recovery longer than the run", lambda r: set_(summ(r), "request_recovery_ms", 1e9)),
        ("a slow request and no retransmission", lambda r: set_(counters(r), "tx_decided_retransmission_packets", 0))]),
    "collected_unavailable_is_not_zero": ("uni_4k", [
        ("an unavailable figure that carries a value", lambda r: col(r)["allocations"].update(allocations=0)),
        ("an unavailable figure without a reason", drop_unavailable_reason),
        ("a figure derived from a counter that was not collected", a_number_from_nothing)]),
    "rss_consistent": ("large_drop", [
        ("a peak below the resident size", lambda r: set_(col(r, "receiver")["process"], "rss_peak_bytes", 1)),
        ("a sample above the peak", first_sample_above_peak),
        ("more held for reassembly than ever resident", lambda r: set_(summ(r, "receiver"), "reassembly_bytes_peak", 2 ** 40))]),
    "thread_cpu_series_consistent": ("uni_4k", [
        ("a thread above the process", lambda r: set_(col(r)["process"]["threads"][1], "cpu_s", 100.0)),
        ("the process far from what the peer itself read", lambda r: set_(col(r)["process"], "cpu_s", 100.0)),
        ("process CPU that goes backwards", process_series_backwards),
        ("CPU of a thread that goes backwards", thread_backwards),
        ("the library receiver thread not found", rename_thread)]),
    "context_switches_consistent": ("uni_4k", [
        ("a total that is not the sum over the threads", lambda r: bump(col(r)["process"], "voluntary_ctxt_switches", 5)),
        ("datagrams exchanged and no switch counted", all_switches_zero)]),
    "socket_drops_consistent": ("uni_4k", [
        ("drops above the datagrams lost", set_drops),
        ("fewer datagrams out at the host than the run sent", host_udp("out_datagrams", 0)),
        ("fewer datagrams in at the host than the run received", host_udp("in_datagrams", 0)),
        ("a host counter that went backwards", host_udp("in_errors", -3))]),
    "kernel_shares_consistent": ("uni_4k", [
        ("NET_RX above all softirqs", lambda r: set_(col(r)["kernel"]["softirq"], "net_rx", col(r)["kernel"]["softirq"]["total"] + 1)),
        ("a share that is not NET_RX over the total", lambda r: set_(col(r)["kernel"]["softirq"], "net_rx_share", 0.0)),
        ("more datagrams reassembled than fragments received", lambda r: set_(col(r)["kernel"]["ip"], "reasm_oks", 5)),
        ("fewer fragments than datagrams fragmented", lambda r: set_(col(r)["kernel"]["ip"], "frag_oks", 5)),
        ("a queue far above the socket buffer", lambda r: set_(col(r, "receiver")["sockets"]["sockets"][0], "rx_queue_peak", 10 ** 9))]),
    "efficiency_figures_consistent": ("uni_4k", [
        ("messages per CPU second not the inverse of CPU per message", lambda r: bump(col(r)["derived"], "messages_per_cpu_s", 1000.0)),
        ("datagrams per call not datagrams over calls", lambda r: bump(col(r)["derived"], "sendmmsg_datagrams_per_call", 1.0)),
        ("cycles per message doubled", break_derived("cycles_per_message", 2)),
        ("cycles per byte halved", break_derived("cycles_per_payload_byte", 0.5)),
        ("instructions per cycle off", break_derived("instructions_per_cycle", 3)),
        ("messages not those of the summary", lambda r: bump(col(r)["derived"], "messages", 1))]),
    "stability_figures_consistent": ("uni_4k", [
        ("a CV that is not the one of the series", lambda r: bump(col(r, "receiver")["stability"], "tx_packets_cv", 0.25)),
        ("a stall that is not in the series", lambda r: bump(col(r, "receiver")["stability"], "stall_intervals", 1)),
        ("intervals not rows minus one", lambda r: bump(col(r, "receiver")["stability"], "intervals", 1))]),
    "allocations_per_message_consistent": ("alloc_4k", [
        ("fewer allocations than messages", lambda r: set_(col(r)["allocations"], "allocations", 3)),
        ("fewer bytes allocated than payload handled", lambda r: set_(col(r)["allocations"], "allocated_bytes", 100)),
        ("a per-message figure that is not the total over the messages", lambda r: bump(col(r)["allocations"], "allocations_per_message", 5.0))]),
    "watermark_order": ("uni_4k", [("a watermark ahead of its owner", lambda r: set_(peer(r, "receiver")["s"]["stats"]["peers"][0], "pccmid", 10**9))]),
}


def main():
    fails = []

    def fail(msg):
        fails.append(msg)
        print("FAILED: " + msg)

    run_checks = {k: v[0] for k, v in mc.CHECKS.items() if v[1] == "run"}
    predicates = {k: v[0] for k, v in mc.CHECKS.items() if v[1] == "predicate"}

    # 1. every check has a way to fail
    for cid in run_checks:
        if cid not in MUTATIONS:
            fail("check %s has no mutation" % cid)
    for cid in MUTATIONS:
        if cid not in run_checks:
            fail("mutation for unknown check %s" % cid)
    cases = {c[0]: c for c in mc.predicate_cases()}
    for cid in predicates:
        if cid not in cases:
            fail("predicate %s has no cases" % cid)

    # 2. the fixtures satisfy every check that applies; every check applies to some fixture
    applied = {cid: 0 for cid in run_checks}
    for name, run in FIXTURES.items():
        for cid, fn in run_checks.items():
            try:
                bad = fn(run)
            except mc.NotApplicable:
                continue
            applied[cid] += 1
            for b in bad:
                fail("fixture %s violates %s: %s" % (name, cid, b))
    for cid, n in applied.items():
        if n == 0:
            fail("check %s applies to no fixture" % cid)

    # 3. a broken counter is caught
    caught = 0
    for cid, (fixture, muts) in MUTATIONS.items():
        if cid not in run_checks:
            continue
        for what, mutate in muts:
            run = copy.deepcopy(FIXTURES[fixture])
            mutate(run)
            try:
                bad = run_checks[cid](run)
            except mc.NotApplicable as e:
                fail("%s: after '%s' the check does not apply (%s)" % (cid, what, e))
                continue
            if not bad:
                fail("%s: '%s' was not caught" % (cid, what))
            else:
                caught += 1

    # 4. predicates: a satisfying and a violating example
    for cid, fn in predicates.items():
        if cid not in cases:
            continue
        _, good, bad = cases[cid]
        if fn(*good):
            fail("%s: the satisfying example fails: %s" % (cid, fn(*good)))
        if not fn(*bad):
            fail("%s: the violating example passes" % cid)
        else:
            caught += 1

    print("selftest: %d checks, %d violations caught, %d failures" % (len(mc.CHECKS), caught, len(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
