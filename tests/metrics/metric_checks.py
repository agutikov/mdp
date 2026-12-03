"""The invariant checks of the metric catalogue (docs/metrics/).

Every metric of the catalogue names one or more checks here. A check is a
function of a *run* (the JSON summaries and CSV time series of the peers of one
loopback scenario) that returns the list of ways the run violates the metric's
definition; an empty list is a pass. A check raises `NotApplicable` when the
run does not carry what it needs (a field the library does not export yet, a
scenario that does not have the property). `predicate_*` checks are pure
functions of numbers: they define what a metric that is not exported yet must
satisfy, and are held by `selftest.py` on a satisfying and a violating example.

Run structure:
  run["peers"]         list of {"name", "s": summary JSON (with "stats"), "series": CSV rows or None,
                       "collected": the collectors' document of the process (tools/collect) or None,
                       "verdicts": the verdict document of the process (mdp_peer --verdicts) or None}
  run["fixed_size"]    every load message has this payload size (bytes), or None
  run["faults"]        some peer installed fault flags (drop, duplicate, reorder, corrupt)
  run["closed"]        the peers talk only to each other on loopback, nothing else on the sockets
  run["block"]         library block_size of the run
  run["limits"]        library limits in force: {"max_reassembly_bytes": n}
"""

import math
import os
import statistics
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import verify_run  # noqa: E402  (the comparison of a verdict document with its summary is written once, there)

HEADER = 20  # bytes of a datagram header (include/mdp/config.h, datagram_header_size)
EOS_PAYLOAD = 56  # bytes of the peer's end-of-stream marker (the test header)
TICK_S = 0.01  # clock tick resolution of the per-thread CPU times
CPU_SHARE_MAX = 1.02  # the CPU of a window is a part of the CPU of the process (the margin: the two reads are a moment apart)
CPU_SHARE_MIN = 0.3  # and not a small part of it (a run with an outage idles inside its window)

CHECKS = {}  # id -> (function, kind)  kind: "run" or "predicate"

# Checks that are meson tests of their own: id -> test name in tests/meson.build.
NEEDS_ALLOCATION_BUILD = {"allocations_per_message_consistent"}  # applies only to a run with the counter preloaded

EXTERNAL = {"percentile_reference": "metrics_histogram", "histogram_concurrent": "timing", "off_mode_no_allocation": "timing_alloc",
            "verdict_rules": "verdicts", "verdict_fixtures": "verdict_fixtures", "verdict_mutations": "mutation",
            "confirmation_cost": "confirmation_cost"}


class NotApplicable(Exception):
    pass


def check(check_id, kind="run"):
    def deco(fn):
        CHECKS[check_id] = (fn, kind)
        return fn

    return deco


def need(cond, why):
    if not cond:
        raise NotApplicable(why)


# ---- accessors ---------------------------------------------------------------

def S(p):
    return p["s"]


def C(p):
    return p["s"]["stats"]["counters"]


def other_ended(c):
    # Messages ended because a datagram did not fit the path MTU (an outcome like a timeout) or because a
    # closing peer refused them (known not delivered): recorded runs from before the counters existed have none.
    return c.get("messages_datagram_exceeds_mtu", 0) + c.get("messages_refused_by_peer", 0)


def G(p):
    return p["s"]["stats"]["gauges"]


def IO(p):
    return p["s"]["stats"]["io"]


def scopes(p):
    """The instance counters and those of every peer entry of one process: (label, counters)."""
    st = p["s"]["stats"]
    yield "instance", st["counters"]
    for e in st["peers"]:
        yield "peer " + e["address"], e["counters"]


def total(run, getter):
    return sum(getter(p) for p in run["peers"])


def close(a, b, rel=1e-6, absolute=1e-9):
    return abs(a - b) <= max(absolute, rel * max(abs(a), abs(b)))


# ---- throughput --------------------------------------------------------------

@check("packet_classes_sum")
def packet_classes_sum(run):
    """Every datagram sent or received is in exactly one class, in packets and in bytes."""
    bad = []
    for p in run["peers"]:
        for label, c in scopes(p):
            w = "%s %s" % (p["name"], label)
            for what in ("packets", "bytes"):
                tx = c["tx_data_" + what] + c["tx_confirmation_" + what] + c["tx_heartbeat_" + what] + c.get("tx_closing_" + what, 0)
                if c["tx_" + what] != tx:
                    bad.append("%s: tx_%s %d != sum of classes %d" % (w, what, c["tx_" + what], tx))
                rx = (c["rx_data_" + what] + c["rx_confirmation_" + what] + c["rx_heartbeat_" + what] + c.get("rx_closing_" + what, 0) +
                      c["rx_other_" + what] + c["rx_malformed_" + what])
                if c["rx_" + what] != rx:
                    bad.append("%s: rx_%s %d != sum of classes %d" % (w, what, c["rx_" + what], rx))
            reasons = sum(v for k, v in c.items() if k.startswith("malformed_"))
            if c["rx_malformed_packets"] != reasons:
                bad.append("%s: rx_malformed_packets %d != sum of reasons %d" % (w, c["rx_malformed_packets"], reasons))
    return bad


@check("rate_matches_counts")
def rate_matches_counts(run):
    """A rate over the window never exceeds the count it is made from; the units agree."""
    bad = []
    for p in run["peers"]:
        s = S(p)
        need(s["window_s"] > 0, "no window")
        n = s["rx_verified"] if s["rate_source"] == "rx_verified" else s["tx_confirmed"]
        nb = s["rx_verified_bytes"] if s["rate_source"] == "rx_verified" else s["tx_payload_bytes"]
        w = p["name"]
        if s["msgs_per_s"] * s["window_s"] > n + 0.5:
            bad.append("%s: msgs_per_s x window %.1f exceeds the %d messages counted" % (w, s["msgs_per_s"] * s["window_s"], n))
        if s["payload_gbytes_per_s"] * s["window_s"] * 1e9 > nb + 1:
            bad.append("%s: payload rate x window exceeds the %d bytes counted" % (w, nb))
        if not close(s["payload_gbit_per_s"], 8 * s["payload_gbytes_per_s"]):
            bad.append("%s: payload_gbit_per_s is not 8 x payload_gbytes_per_s" % w)
        want = s["payload_gbytes_per_s"] if s["primary_metric"] == "payload_gbytes_per_s" else s["msgs_per_s"]
        if not close(s["primary_value"], want):
            bad.append("%s: primary_value is not the metric it names" % w)
    return bad


# ---- goodput -----------------------------------------------------------------

@check("goodput_label_conditions")
def goodput_label_conditions(run):
    """A rate is labelled goodput exactly when it counts verified messages at the receiver of a clean, drained run."""
    bad = []
    for p in run["peers"]:
        s = S(p)
        good = (s["rate_source"] == "rx_verified" and s["verify"] and s["verification_clean"] and
                s["drain_completed"] and s["exit_status"] == 0 and (p.get("verdicts") or {"eligible": True})["eligible"])
        if (s["primary_label"] == "goodput") != good:
            bad.append("%s: primary_label %r but the conditions say %s" % (p["name"], s["primary_label"], "goodput" if good else "wire rate"))
        if s["exit_status"] == 0 and (s["rx_mismatches"] or s["rx_duplicates"] or s["rx_missing"] or s["tx_timed_out"]):
            bad.append("%s: exit status 0 with mismatches, duplicates, missing or given-up messages" % p["name"])
    return bad


@check("verdicts_consistent")
def verdicts_consistent(run):
    """The verdict document of a run says what the summary says: the exit status, the failure text, the label of the rates and the counts."""
    bad = []
    seen = False
    for p in run["peers"]:
        d = p.get("verdicts")
        if d is None:
            continue
        seen = True
        failed = [n for n, x in d["verdicts"].items() if x["status"] == "fail"]
        if d["failed"] != failed:
            bad.append("%s: failed %s but the verdicts that failed are %s" % (p["name"], d["failed"], failed))
        bad += ["%s: %s" % (p["name"], e) for e in verify_run.cross_check(d, S(p))]
    need(seen, "no verdict document")
    return bad


@check("delivered_le_sent")
def delivered_le_sent(run):
    """What the receiving applications got never exceeds what was sent, in messages and in payload bytes."""
    bad = []
    load_sent = total(run, lambda p: S(p)["tx_messages"] + S(p)["responses_sent"])
    got = total(run, lambda p: S(p)["rx_verified"])
    if got > load_sent:
        bad.append("verified messages %d exceed load messages sent %d" % (got, load_sent))
    if run.get("same_size_answers", True):
        sent_bytes = total(run, lambda p: S(p)["tx_payload_bytes"])
        if all(S(p)["responses_sent"] == 0 for p in run["peers"]):
            got_bytes = total(run, lambda p: S(p)["rx_verified_bytes"])
            if got_bytes > sent_bytes:
                bad.append("verified payload bytes %d exceed payload bytes sent %d" % (got_bytes, sent_bytes))
    lib_sent = total(run, lambda p: S(p)["tx_messages"] + S(p)["responses_sent"] + S(p)["eos_sent"])
    lib_delivered = total(run, lambda p: C(p)["messages_delivered"])
    if lib_delivered > lib_sent:
        bad.append("library delivered %d messages, applications sent %d" % (lib_delivered, lib_sent))
    for p in run["peers"]:
        c = C(p)
        if c["messages_confirmed_delivered"] > c["messages_confirmed_received"]:
            bad.append("%s: more delivered confirmations (%d) than received ones (%d)" %
                       (p["name"], c["messages_confirmed_delivered"], c["messages_confirmed_received"]))
        if c["messages_confirmed_received"] > c["messages_sent"]:
            bad.append("%s: more messages confirmed (%d) than datagrams sent (%d)" %
                       (p["name"], c["messages_confirmed_received"], c["messages_sent"]))
        if c["messages_delivered"] > c["messages_received"]:
            bad.append("%s: messages_delivered %d above messages_received %d" % (p["name"], c["messages_delivered"], c["messages_received"]))
    return bad


@check("exactly_once")
def exactly_once(run):
    """A run that reports verification clean delivered every message once, intact."""
    bad = []
    for p in run["peers"]:
        s = S(p)
        need(s["verify"], "verification off")
        if s["verification_clean"] and (s["rx_duplicates"] or s["rx_mismatches"] or s["rx_missing"]):
            bad.append("%s: verification_clean with %d duplicates, %d mismatches, %d missing" %
                       (p["name"], s["rx_duplicates"], s["rx_mismatches"], s["rx_missing"]))
        per_source = sum(x["duplicates"] for x in s["sources"])
        if per_source != s["rx_duplicates"]:
            bad.append("%s: duplicates per source %d != rx_duplicates %d" % (p["name"], per_source, s["rx_duplicates"]))
        got = sum(x["received"] for x in s["sources"])
        if got != s["rx_verified"]:
            bad.append("%s: messages per source %d != rx_verified %d" % (p["name"], got, s["rx_verified"]))
    return bad


# ---- latency and tail latency -------------------------------------------------

KINDS = ("confirm", "oneway", "rtt")
INTENDED = ("confirm_intended", "rtt_intended")  # measured from the intended send time (open loop)
ALL_KINDS = KINDS + INTENDED


@check("latency_histogram_consistent")
def latency_histogram_consistent(run):
    """Latency samples are counted like the events they time, and no latency exceeds the run."""
    bad = []
    for p in run["peers"]:
        s = S(p)
        w = p["name"]
        if s["confirm_count"] != s["tx_confirmed"]:
            bad.append("%s: confirm_count %d != tx_confirmed %d" % (w, s["confirm_count"], s["tx_confirmed"]))
        if s["rtt_count"] != s["responses_received"]:
            bad.append("%s: rtt_count %d != responses_received %d" % (w, s["rtt_count"], s["responses_received"]))
        if s["oneway_count"] + s["rtt_count"] != s["rx_verified"]:
            bad.append("%s: oneway_count + rtt_count %d != rx_verified %d" % (w, s["oneway_count"] + s["rtt_count"], s["rx_verified"]))
        for k in ALL_KINDS:
            if s[k + "_count"] == 0:
                if any(s[k + "_us_" + q] != 0 for q in ("mean", "p50", "p90", "p95", "p99", "p999", "max")):
                    bad.append("%s: %s has no samples but a non-zero value" % (w, k))
                continue
            if s[k + "_us_max"] > s["run_s"] * 1e6:
                bad.append("%s: %s_us_max %.0f exceeds the run (%.0f us)" % (w, k, s[k + "_us_max"], s["run_s"] * 1e6))
            if s[k + "_us_mean"] > s[k + "_us_max"] * (1 + 1e-9) or s[k + "_us_mean"] < 0:
                bad.append("%s: %s_us_mean %.1f outside [0, max]" % (w, k, s[k + "_us_mean"]))
    return bad


@check("percentiles_monotone")
def percentiles_monotone(run):
    """p50 <= p90 <= p95 <= p99 <= p99.9 <= max for every latency kind of the peer."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        for k in ALL_KINDS:
            if s[k + "_count"] == 0:
                continue
            seen = True
            q = [s[k + "_us_" + n] for n in ("p50", "p90", "p95", "p99", "p999", "max")]
            if any(a > b for a, b in zip(q, q[1:])):
                bad.append("%s: %s percentiles not monotone: %s" % (p["name"], k, q))
    need(seen, "no latency samples")
    return bad


@check("schedule_lag_consistent")
def schedule_lag_consistent(run):
    """Open loop: a late send is a send more than 1 ms behind its intended time, and the lag maximum says so."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        if s["mode"] == "receive_only":
            continue
        seen = True
        w = p["name"]
        if s["late_sends"] > s["tx_messages"] + s["eos_sent"] + s["responses_sent"]:
            bad.append("%s: late_sends %d above the messages sent" % (w, s["late_sends"]))
        if s["late_sends"] > 0 and s["schedule_lag_max_us"] < 1000:
            bad.append("%s: %d late sends but schedule_lag_max_us %.0f < 1000" % (w, s["late_sends"], s["schedule_lag_max_us"]))
        if s["mode"] == "closed_loop" and (s["late_sends"] or s["schedule_lag_max_us"]):
            bad.append("%s: closed loop reports a schedule lag" % w)
    need(seen, "no sender")
    return bad


@check("intended_latency_not_below")
def intended_latency_not_below(run):
    """Open loop: every message has an intended send time, and the latency from it is never below the latency from the build time; a closed loop has none."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        w = p["name"]
        if s["mode"] == "receive_only":
            continue
        for plain, intended in (("confirm", "confirm_intended"), ("rtt", "rtt_intended")):
            n_plain, n = s[plain + "_count"], s[intended + "_count"]
            if s["mode"] != "open_loop":
                seen = True
                if n != 0:
                    bad.append("%s: %s has %d samples in a closed loop" % (w, intended, n))
                continue
            if n_plain == 0:
                continue
            seen = True
            # Every message of an open loop has an intended time; a late response (for a request no longer open) has none.
            want = n_plain - (s["late_responses"] if plain == "rtt" else 0)
            if n != want:
                bad.append("%s: %s_count %d, %d expected" % (w, intended, n, want))
                continue
            if want != n_plain:
                continue  # the two histograms hold different samples: only the counts are comparable
            if s[intended + "_us_mean"] < s[plain + "_us_mean"] * (1 - 1e-9):
                bad.append("%s: %s_us_mean %.3f below %s_us_mean %.3f" % (w, intended, s[intended + "_us_mean"], plain, s[plain + "_us_mean"]))
            for q in ("p50", "p90", "p95", "p99", "p999", "max"):
                if s[intended + "_us_" + q] < s[plain + "_us_" + q]:
                    bad.append("%s: %s_us_%s %.3f below %s_us_%s %.3f" % (w, intended, q, s[intended + "_us_" + q], plain, q, s[plain + "_us_" + q]))
    need(seen, "no sender")
    return bad


@check("library_latency_consistent")
def library_latency_consistent(run):
    """The library's own timing: samples are counted like the events they time (the second confirmation is not timed), confirm = queue_wait + network for every message, the instance is the sum of its peers, percentiles are ordered, and the trace counts the outcomes; off, everything is zero."""
    bad = []
    seen = False
    lib_kinds = ("queue_wait", "confirm", "network", "receive_wait")
    qs = ("p50_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns")
    for p in run["peers"]:
        st, c, s = p["s"]["stats"], C(p), S(p)
        w = p["name"]
        tr = st["trace"]
        if not st["latency_histograms"]:
            for scope, lat in [("instance", st["latency"])] + [("peer " + e["address"], e["latency"]) for e in st["peers"]]:
                if any(v != 0 for k in lib_kinds for v in lat[k].values()):
                    bad.append("%s %s: timing off but a latency summary is not zero" % (w, scope))
        else:
            seen = True
            for scope, lat, ctr in [("instance", st["latency"], c)] + [("peer " + e["address"], e["latency"], e["counters"]) for e in st["peers"]]:
                who = "%s %s" % (w, scope)
                if lat["confirm"]["count"] != ctr["messages_confirmed_received"]:
                    bad.append("%s: confirm count %d != messages_confirmed_received %d" % (who, lat["confirm"]["count"], ctr["messages_confirmed_received"]))
                if lat["queue_wait"]["count"] != lat["confirm"]["count"] or lat["network"]["count"] != lat["confirm"]["count"]:
                    bad.append("%s: confirm, queue_wait and network count different samples" % who)
                if lat["confirm"]["sum_ns"] != lat["queue_wait"]["sum_ns"] + lat["network"]["sum_ns"]:
                    bad.append("%s: confirm sum %d != queue_wait sum %d + network sum %d" %
                               (who, lat["confirm"]["sum_ns"], lat["queue_wait"]["sum_ns"], lat["network"]["sum_ns"]))
                for part in ("queue_wait", "network"):
                    if any(lat["confirm"][q] < lat[part][q] for q in qs):
                        bad.append("%s: confirm percentiles below those of %s" % (who, part))
                if lat["receive_wait"]["count"] != ctr["messages_delivered"]:
                    bad.append("%s: receive_wait count %d != messages_delivered %d" % (who, lat["receive_wait"]["count"], ctr["messages_delivered"]))
                for k in lib_kinds:
                    x = lat[k]
                    row = [x[q] for q in qs]
                    if any(a > b for a, b in zip(row, row[1:])):
                        bad.append("%s: %s percentiles not ordered: %s" % (who, k, row))
                    if x["count"] == 0 and any(x[f] != 0 for f in x):
                        bad.append("%s: %s has no samples but a non-zero value" % (who, k))
                    if x["count"] and x["sum_ns"] < x["max_ns"]:
                        bad.append("%s: %s sum below its maximum" % (who, k))
                    if x["max_ns"] > s["run_s"] * 1e9:
                        bad.append("%s: %s max %d ns exceeds the run" % (who, k, x["max_ns"]))
            if s["tx_confirmed"] > st["latency"]["confirm"]["count"]:
                bad.append("%s: the peer saw %d confirmations, the library timed %d" % (w, s["tx_confirmed"], st["latency"]["confirm"]["count"]))
            if c["peers_evicted"] == 0:
                for k in lib_kinds:
                    for f in ("count", "sum_ns"):
                        total = sum(e["latency"][k][f] for e in st["peers"])
                        if total != st["latency"][k][f]:
                            bad.append("%s: %s %s over the peers %d != instance %d" % (w, k, f, total, st["latency"][k][f]))
        outcomes = (c["messages_confirmed_received"] + c["messages_timed_out"] + c["messages_peer_restarted"] + other_ended(c) +
                    c["messages_delivered"])
        if tr["capacity"] == 0:
            if tr["records"] or tr["overwritten"]:
                bad.append("%s: no trace but %d records" % (w, tr["records"]))
        else:
            if tr["records"] != outcomes:
                bad.append("%s: trace records %d != outcomes %d (confirmed, timed out, restarted, received)" % (w, tr["records"], outcomes))
            if tr["overwritten"] != max(0, tr["records"] - tr["capacity"]):
                bad.append("%s: trace overwritten %d, records %d, capacity %d" % (w, tr["overwritten"], tr["records"], tr["capacity"]))
    need(seen, "library timing off in every peer")
    return bad


# ---- reliability -------------------------------------------------------------

@check("wire_conservation")
def wire_conservation(run):
    """On a closed loopback run nothing arrives that was not sent; without faults no data datagram is lost."""
    need(run["closed"] and len(run["peers"]) >= 2, "not a closed run of two peers or more")
    bad = []
    for cls in ("data", "confirmation", "heartbeat"):
        for what in ("packets", "bytes"):
            tx = total(run, lambda p: C(p)["tx_%s_%s" % (cls, what)])
            rx = total(run, lambda p: C(p)["rx_%s_%s" % (cls, what)])
            if rx > tx:
                bad.append("%s %s: received %d, sent %d" % (cls, what, rx, tx))
            if cls == "data" and not run["faults"] and rx != tx:
                bad.append("data %s: received %d, sent %d, without faults" % (what, rx, tx))
    if not run["faults"]:
        mal = total(run, lambda p: C(p)["rx_malformed_packets"] + C(p)["rx_other_packets"])
        if mal:
            bad.append("%d malformed or unknown datagrams in a run without faults" % mal)
    return bad


@check("retransmission_counters_ordered")
def retransmission_counters_ordered(run):
    """Retransmissions are part of the datagrams sent; blocks are part of the data datagrams."""
    bad = []
    for p in run["peers"]:
        for label, c in scopes(p):
            w = "%s %s" % (p["name"], label)
            chain = [("blocks_retransmitted", c["blocks_retransmitted"]), ("retransmissions_data", c["retransmissions_data"]),
                     ("tx_data_packets", c["tx_data_packets"])]
            for (n1, v1), (n2, v2) in zip(chain, chain[1:]):
                if v1 > v2:
                    bad.append("%s: %s %d > %s %d" % (w, n1, v1, n2, v2))
            if c["blocks_sent"] > c["tx_data_packets"] or c["blocks_retransmitted"] > c["blocks_sent"]:
                bad.append("%s: blocks_sent %d / blocks_retransmitted %d outside tx_data_packets %d" %
                           (w, c["blocks_sent"], c["blocks_retransmitted"], c["tx_data_packets"]))
            if c["messages_sent"] != c["tx_data_packets"]:
                bad.append("%s: messages_sent %d != tx_data_packets %d" % (w, c["messages_sent"], c["tx_data_packets"]))
    return bad


@check("message_conservation")
def message_conservation(run):
    """After the drain every message sent is confirmed, given up, or ended by a restart; nothing is outstanding."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        w = p["name"]
        if s["tx_confirmed"] > s["tx_messages"]:
            bad.append("%s: tx_confirmed %d > tx_messages %d" % (w, s["tx_confirmed"], s["tx_messages"]))
        if s["tx_messages"] == 0 or not s["drain_completed"]:
            continue
        seen = True
        ended = s["tx_confirmed"] + s["tx_timed_out"] + s["tx_peer_restarted"] + s.get("tx_refused", 0)
        if ended < s["tx_messages"]:
            bad.append("%s: %d messages sent, %d confirmed, %d given up, %d ended by restart: %d outstanding after the drain" %
                       (w, s["tx_messages"], s["tx_confirmed"], s["tx_timed_out"], s["tx_peer_restarted"], s["tx_messages"] - ended))
        if s["requests_sent"]:
            answered = s["responses_received"] - s["late_responses"] + s["requests_timed_out"]
            if answered != s["requests_sent"]:
                bad.append("%s: %d requests sent, %d answered or given up" % (w, s["requests_sent"], answered))
        if G(p)["pending_transmissions"] != 0:
            bad.append("%s: pending_transmissions %d after the drain" % (w, G(p)["pending_transmissions"]))
    need(seen, "no sender that drained")
    return bad


@check("given_up_is_not_clean")
def given_up_is_not_clean(run):
    """A message the library gave up has an unknown outcome: the run is not clean and its exit status is not 0."""
    bad = []
    for p in run["peers"]:
        s = S(p)
        if (s["tx_timed_out"] or s["tx_peer_restarted"] or s.get("tx_refused", 0)) and (s["verification_clean"] or s["exit_status"] == 0):
            bad.append("%s: messages given up or restarted but the run is clean" % p["name"])
        c = C(p)
        if c["messages_timed_out"] < s["tx_timed_out"]:
            bad.append("%s: library messages_timed_out %d below the peer's tx_timed_out %d" % (p["name"], c["messages_timed_out"], s["tx_timed_out"]))
    return bad


@check("receive_side_counters_bounded")
def receive_side_counters_bounded(run):
    """Duplicates, stale drops, queue drops and reorderings are counted among the data datagrams received."""
    bad = []
    for p in run["peers"]:
        c = C(p)
        dropped = c["duplicates_dropped"] + c["stale_dropped"] + c["rx_queue_full"]
        if dropped > c["rx_data_packets"]:
            bad.append("%s: %d data datagrams dropped as duplicate, stale or queue full, %d received" % (p["name"], dropped, c["rx_data_packets"]))
        if c["reordered_seen"] > c["rx_data_packets"]:
            bad.append("%s: reordered_seen %d > rx_data_packets %d" % (p["name"], c["reordered_seen"], c["rx_data_packets"]))
        if c["window_anomalies"] != 0:
            bad.append("%s: window_anomalies %d" % (p["name"], c["window_anomalies"]))
        if not run["faults"] and c["duplicates_dropped"] and C(p)["rx_data_packets"] and not total(run, lambda q: C(q)["retransmissions_data"]):
            bad.append("%s: duplicates without a retransmission and without faults" % p["name"])
    return bad


# ---- protocol overhead -------------------------------------------------------

@check("overhead_decomposition")
def overhead_decomposition(run):
    """tx_bytes is payload plus headers plus service bytes; every share is in [0, 1] and they sum to 1."""
    bad = []
    for p in run["peers"]:
        c = C(p)
        w = p["name"]
        if c["tx_bytes"] == 0:
            continue
        payload = c["tx_data_bytes"] - HEADER * c["tx_data_packets"]
        if payload < 0:
            bad.append("%s: data bytes %d below %d header bytes" % (w, c["tx_data_bytes"], HEADER * c["tx_data_packets"]))
            continue
        parts = {"payload": payload, "header": HEADER * c["tx_data_packets"], "confirmation": c["tx_confirmation_bytes"],
                 "heartbeat": c["tx_heartbeat_bytes"], "closing": c.get("tx_closing_bytes", 0)}
        if sum(parts.values()) != c["tx_bytes"]:
            bad.append("%s: parts %s do not sum to tx_bytes %d" % (w, parts, c["tx_bytes"]))
        shares = [v / c["tx_bytes"] for v in parts.values()]
        if any(x < 0 or x > 1 for x in shares) or not close(sum(shares), 1.0):
            bad.append("%s: shares %s" % (w, shares))
    return bad


@check("payload_bytes_identity")
def payload_bytes_identity(run):
    """Known answer: with no retransmission and no fault, the payload bytes on the wire are the payload bytes the application sent."""
    bad = []
    seen = False
    for p in run["peers"]:
        c, s = C(p), S(p)
        if run["faults"] or c["retransmissions_data"] or c["filter_duplicated"] or c["filter_tx_dropped"]:
            continue
        seen = True
        payload = c["tx_data_bytes"] - HEADER * c["tx_data_packets"]
        want = s["tx_payload_bytes"] + EOS_PAYLOAD * s["eos_sent"]
        if s["responses_sent"]:
            need(run["fixed_size"], "responses of unknown size")
            want += run["fixed_size"] * s["responses_sent"]
        if payload != want:
            bad.append("%s: payload bytes on the wire %d, application payload bytes %d" % (p["name"], payload, want))
        if run["fixed_size"]:
            first = 0
            packets_per = -(-run["fixed_size"] // run["block"])
            n = s["tx_messages"] + s["responses_sent"]
            first = n * packets_per + s["eos_sent"]
            if c["tx_data_packets"] != first:
                bad.append("%s: %d data datagrams, %d expected for %d messages of %d bytes" %
                           (p["name"], c["tx_data_packets"], first, n, run["fixed_size"]))
    need(seen, "every peer retransmitted or ran with faults")
    return bad


@check("retransmitted_share_peer_field")
def retransmitted_share_peer_field(run):
    """The peer's retransmitted_bytes_share is the library's retransmitted bytes over the bytes it decided to send, also when the peer's own fault filter drops or duplicates datagrams."""
    bad = []
    seen = False
    for p in run["peers"]:
        c, s = C(p), S(p)
        if c["tx_decided_bytes"] == 0:
            continue
        seen = True
        bad += predicate_retransmitted_share(c["tx_decided_retransmission_bytes"], c["tx_decided_bytes"],
                                             s["retransmitted_bytes_share"], p["name"])
    need(seen, "no peer sent a datagram")
    return bad


@check("predicate_retransmitted_share", "predicate")
def predicate_retransmitted_share(retransmitted_bytes, bytes_decided, share, name="run"):
    """The share is exactly the retransmitted bytes over the bytes the library decided to send, and lies in [0, 1]."""
    bad = []
    if retransmitted_bytes > bytes_decided:
        bad.append("%s: %d retransmitted bytes of %d decided" % (name, retransmitted_bytes, bytes_decided))
        return bad
    if not (0 <= share <= 1):
        bad.append("%s: share %.9f outside [0, 1]" % (name, share))
    want = retransmitted_bytes / bytes_decided if bytes_decided else 0.0
    if not close(share, want, rel=1e-8, absolute=1e-12):
        bad.append("%s: share %.9f, the library's counters say %d / %d = %.9f" % (name, share, retransmitted_bytes, bytes_decided, want))
    return bad


@check("decided_counters_consistent")
def decided_counters_consistent(run):
    """What the library decides to send, counted before the packet filter, agrees with what it handed to the kernel and with what the filter did: tx = decided - dropped + duplicated (a batch stop() interrupted aside); without a filter they are equal."""
    bad = []
    for p in run["peers"]:
        c = C(p)
        for label, k in scopes(p):
            w = "%s %s" % (p["name"], label)
            if k["tx_decided_retransmission_packets"] < k["retransmissions_data"]:
                bad.append("%s: %d retransmissions decided, %d sent" %
                           (w, k["tx_decided_retransmission_packets"], k["retransmissions_data"]))
            if k["tx_decided_retransmission_packets"] > k["tx_decided_packets"] or k["tx_decided_retransmission_bytes"] > k["tx_decided_bytes"]:
                bad.append("%s: more retransmissions decided than datagrams" % w)
            if k["tx_decided_retransmission_bytes"] < (HEADER + 1) * k["tx_decided_retransmission_packets"]:
                bad.append("%s: %d retransmitted bytes for %d datagrams" % (w, k["tx_decided_retransmission_bytes"], k["tx_decided_retransmission_packets"]))
            if k["tx_decided_bytes"] < HEADER * k["tx_decided_packets"]:
                bad.append("%s: %d bytes decided for %d datagrams" % (w, k["tx_decided_bytes"], k["tx_decided_packets"]))
        if not p["s"]["drain_completed"]:
            continue
        # a batch that stop() interrupts between the decision and the kernel call leaves its datagrams unsent: an idle
        # sender's batch holds the service datagrams of every peer, a heartbeat, a confirmation and a closing notice each
        kernel = c["tx_decided_packets"] - c["filter_tx_dropped"] + c["filter_duplicated"]
        if not (0 <= kernel - c["tx_packets"] <= 3 * max(1, len(p["s"]["stats"]["peers"]))):
            bad.append("%s: %d datagrams sent, %d decided, %d dropped and %d duplicated by the filter" %
                       (p["name"], c["tx_packets"], c["tx_decided_packets"], c["filter_tx_dropped"], c["filter_duplicated"]))
        if not (c["filter_tx_dropped"] or c["filter_duplicated"] or c["filter_delayed"] or c["filter_corrupted"]):
            if c["tx_bytes"] > c["tx_decided_bytes"] or c["retransmissions_data"] != c["tx_decided_retransmission_packets"]:
                bad.append("%s: without a filter tx_bytes %d / retransmissions %d differ from decided %d / %d" %
                           (p["name"], c["tx_bytes"], c["retransmissions_data"], c["tx_decided_bytes"], c["tx_decided_retransmission_packets"]))
    return bad


# ---- resources, CPU efficiency -------------------------------------------------

@check("cpu_threads_le_process")
def cpu_threads_le_process(run):
    """Per-thread CPU times add up to no more than the process's, and no thread runs longer than the run."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        if not s["cpu_threads_known"]:
            continue
        seen = True
        threads = s["cpu_recv_thread_s"] + s["cpu_send_thread_s"] + s["cpu_app_threads_s"]
        proc = s["cpu_user_s"] + s["cpu_system_s"]
        if threads > proc + 4 * TICK_S:
            bad.append("%s: threads %.3f s above the process %.3f s" % (p["name"], threads, proc))
        for k in ("cpu_recv_thread_s", "cpu_send_thread_s"):
            if s[k] > s["run_s"] + 2 * TICK_S:
                bad.append("%s: %s %.3f s above the run %.3f s" % (p["name"], k, s[k], s["run_s"]))
    need(seen, "per-thread CPU unavailable")
    return bad


@check("reassembly_within_limit")
def reassembly_within_limit(run):
    """The memory held by incomplete messages never exceeds max_reassembly_bytes; the peak is at least the end value."""
    need(run["limits"].get("max_reassembly_bytes"), "limit not set by the scenario")
    lim = run["limits"]["max_reassembly_bytes"]
    bad = []
    for p in run["peers"]:
        s = S(p)
        if s["reassembly_bytes_peak"] > lim:
            bad.append("%s: reassembly_bytes_peak %d above the limit %d" % (p["name"], s["reassembly_bytes_peak"], lim))
        if G(p)["reassembly_bytes"] > lim:
            bad.append("%s: reassembly_bytes %d above the limit %d" % (p["name"], G(p)["reassembly_bytes"], lim))
        if G(p)["reassembly_bytes"] > s["reassembly_bytes_peak"] and s["reassembly_bytes_peak"]:
            bad.append("%s: end value above the peak" % p["name"])
        for row in p["series"] or []:
            if row["scope"] == "instance" and int(row["reassembly_bytes"]) > lim:
                bad.append("%s: reassembly_bytes %s above the limit in the series" % (p["name"], row["reassembly_bytes"]))
                break
    return bad


@check("cpu_per_msg_per_byte")
def cpu_per_msg_per_byte(run):
    """Known answer for fixed sizes: both CPU figures share one numerator, so their ratio is the mean message size."""
    need(run["fixed_size"], "sizes vary")
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        if s["cpu_ns_per_msg"] <= 0 or s["cpu_ns_per_byte"] <= 0:
            continue
        seen = True
        ratio = s["cpu_ns_per_msg"] / s["cpu_ns_per_byte"]
        if abs(ratio - run["fixed_size"]) > 0.02 * run["fixed_size"]:
            bad.append("%s: cpu_ns_per_msg / cpu_ns_per_byte = %.1f, messages are %d bytes" % (p["name"], ratio, run["fixed_size"]))
    need(seen, "no CPU figures")
    return bad


@check("cpu_per_message_handled")
def cpu_per_message_handled(run):
    """The CPU of the window over the messages sent, responses sent and messages received is most of the process CPU and never more.

    A message is one send() or one receive(). The window is a part of the life of the process, so the product cannot
    exceed the process CPU; a peer that leaves its responses out of the count reads twice the value and fails that bound.
    """
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        total_ns = (s["cpu_user_s"] + s["cpu_system_s"]) * 1e9
        if s["cpu_ns_per_msg"] <= 0 or total_ns <= 0:
            continue
        seen = True
        handled = s["tx_messages"] + s["responses_sent"] + s["rx_messages"]
        share = s["cpu_ns_per_msg"] * handled / total_ns
        if share > CPU_SHARE_MAX or share < CPU_SHARE_MIN:
            bad.append("%s: cpu_ns_per_msg %.0f over %d messages sent, responses sent and messages received is %.2f of "
                       "the process CPU %.3f s (expected between %.2f and %.2f)"
                       % (p["name"], s["cpu_ns_per_msg"], handled, share, total_ns / 1e9, CPU_SHARE_MIN, CPU_SHARE_MAX))
    need(seen, "no CPU figures")
    return bad


# ---- kernel ------------------------------------------------------------------

@check("batch_counters_consistent")
def batch_counters_consistent(run):
    """Every datagram goes through a counted sendmmsg/recvmmsg call; a call carries at least one datagram."""
    bad = []
    for p in run["peers"]:
        io, c = IO(p), C(p)
        w = p["name"]
        if io["sendmmsg_datagrams"] != c["tx_packets"]:
            bad.append("%s: sendmmsg_datagrams %d != tx_packets %d" % (w, io["sendmmsg_datagrams"], c["tx_packets"]))
        if io["recvmmsg_datagrams"] != c["rx_packets"] and not run["faults"]:
            bad.append("%s: recvmmsg_datagrams %d != rx_packets %d" % (w, io["recvmmsg_datagrams"], c["rx_packets"]))
        for k in ("send", "recv"):
            if io[k + "mmsg_calls"] > io[k + "mmsg_datagrams"] or (io[k + "mmsg_datagrams"] > 0 and io[k + "mmsg_calls"] == 0):
                bad.append("%s: %smmsg_calls %d for %d datagrams" % (w, k, io[k + "mmsg_calls"], io[k + "mmsg_datagrams"]))
        sock = p["s"]["stats"]["socket"]
        if sock["socket_receive_buffer"] <= 0 or sock["socket_send_buffer"] <= 0:
            bad.append("%s: socket buffer sizes not read back" % w)
    return bad


# ---- stability ---------------------------------------------------------------

def series_rows(p, scope="instance"):
    return [r for r in (p["series"] or []) if r["scope"] == scope]


@check("timeseries_conservation")
def timeseries_conservation(run):
    """Counters never decrease between samples, time never goes back, and the interval rates add up to the final count."""
    bad = []
    seen = False
    for p in run["peers"]:
        rows = series_rows(p)
        if len(rows) < 2:
            continue
        seen = True
        t = [float(r["t_ms"]) for r in rows]
        if any(b < a for a, b in zip(t, t[1:])):  # whole milliseconds: two samples may share one
            bad.append("%s: t_ms decreases" % p["name"])
        for k in ("tx_packets", "rx_packets", "tx_bytes", "rx_bytes", "messages_delivered", "retransmissions_data"):
            v = [int(r[k]) for r in rows]
            if any(b < a for a, b in zip(v, v[1:])):
                bad.append("%s: %s decreases between samples" % (p["name"], k))
            if v[-1] != C(p)[k]:
                bad.append("%s: last sample of %s %d != final statistics %d" % (p["name"], k, v[-1], C(p)[k]))
            deltas = [b - a for a, b in zip(v, v[1:])]
            if sum(deltas) != v[-1] - v[0]:
                bad.append("%s: interval deltas of %s do not add up" % (p["name"], k))
    need(seen, "no time series")
    return bad


@check("fairness_jain_bounds")
def fairness_jain_bounds(run):
    """Jain's index of the per-source counts is in [1/n, 1], and is 1 when every source delivered the same count."""
    bad = []
    seen = False
    for p in run["peers"]:
        xs = [x["received"] for x in S(p)["sources"] if x["stream"] == "data"]
        if len(xs) < 2:
            continue
        seen = True
        j = jain(xs)
        if not (1 / len(xs) - 1e-12 <= j <= 1 + 1e-12):
            bad.append("%s: index %.6f outside [1/%d, 1]" % (p["name"], j, len(xs)))
        if len(set(xs)) == 1 and not close(j, 1.0):
            bad.append("%s: equal counts %s but index %.6f" % (p["name"], xs, j))
        if run.get("equal_sources") and not close(j, 1.0):
            bad.append("%s: sources sent equally and completed, index %.6f from %s" % (p["name"], j, xs))
    need(seen, "fewer than two sources at a receiver")
    return bad


def jain(xs):
    s = sum(xs)
    return (s * s) / (len(xs) * sum(x * x for x in xs)) if s else 1.0


# ---- internal state ----------------------------------------------------------

@check("gauges_sum_over_peers")
def gauges_sum_over_peers(run):
    """The instance gauges are the sums over its peers."""
    bad = []
    for p in run["peers"]:
        st = p["s"]["stats"]
        for k, v in st["gauges"].items():
            sm = sum(e["gauges"][k] for e in st["peers"])
            if sm != v:
                bad.append("%s: gauge %s instance %d != sum over peers %d" % (p["name"], k, v, sm))
        if st["peer_count"] != len(st["peers"]):
            bad.append("%s: peer_count %d != %d entries" % (p["name"], st["peer_count"], len(st["peers"])))
    return bad


@check("drained_gauges_zero")
def drained_gauges_zero(run):
    """After a completed drain nothing is pending, incomplete or queued."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        if not s["drain_completed"]:
            continue
        seen = True
        g = G(p)
        for k in ("pending_transmissions", "incomplete_messages", "reassembly_bytes", "delivery_queue_length"):
            if g[k] != 0:
                bad.append("%s: %s = %d after the drain" % (p["name"], k, g[k]))
        if g["pending_confirmations"] > C(p)["messages_received"]:
            bad.append("%s: pending_confirmations %d above messages_received %d" % (p["name"], g["pending_confirmations"], C(p)["messages_received"]))
    need(seen, "no drained peer")
    return bad


@check("watermark_order")
def watermark_order(run):
    """A watermark announced by a peer is never ahead of what that peer holds; both only grow."""
    bad = []
    peers = run["peers"]
    need(len(peers) == 2, "pairwise check")
    a, b = peers
    for x, y in ((a, b), (b, a)):
        ex, ey = x["s"]["stats"]["peers"], y["s"]["stats"]["peers"]
        need(ex and ey, "no peer entries")
        if ex[0]["pccmid"] > ey[0]["ccmid"]:
            bad.append("%s announces nothing beyond: pccmid %d above the other side's ccmid %d" % (x["name"], ex[0]["pccmid"], ey[0]["ccmid"]))
    for p in peers:
        rows = series_rows(p, "peer")
        for col in ("ccmid", "pccmid"):
            v = [int(r[col]) for r in rows if r[col] != ""]
            if any(q < w for w, q in zip(v, v[1:])):
                bad.append("%s: %s decreases in the series" % (p["name"], col))
    return bad


# ---- recovery ----------------------------------------------------------------

def rto_ns(p):
    """The retransmission timeout the peer's library ran with, in nanoseconds (from the summary's configuration)."""
    cfg = dict(kv.split("=", 1) for kv in S(p)["library_config"].split(";") if "=" in kv)
    text = cfg.get("packet_retransmission_timeout", "200ms")
    for suffix, scale in (("ms", 1e6), ("us", 1e3), ("s", 1e9), ("m", 60e9)):
        if text.endswith(suffix) and text[:-len(suffix)].replace(".", "").isdigit():
            return float(text[:-len(suffix)]) * scale
    raise NotApplicable("unreadable packet_retransmission_timeout %r" % text)


def recovery_of(p):
    st = p["s"]["stats"]
    need(st["recovery_histograms"], "recovery_histograms off")
    return st["recovery"]


def ordered_summary(x, keys, w, bad, what):
    v = [x[k] for k in keys]
    if any(b < a for a, b in zip(v, v[1:])):
        bad.append("%s: %s percentiles %s not ordered" % (w, what, v))
    if x["count"] == 0 and any(x[k] for k in x):
        bad.append("%s: %s has no samples and is not zero" % (w, what))


@check("retransmission_latency_bound")
def retransmission_latency_bound(run):
    """One latency sample per retransmission decided, none below the retransmission timeout (the sum and the percentiles say so), none above the run."""
    bad = []
    seen = False
    for p in run["peers"]:
        rec, c, s = recovery_of(p), C(p), S(p)
        x = rec["retransmission_latency"]
        w = p["name"]
        rto = rto_ns(p)
        ordered_summary(x, ("p50_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns"), w, bad, "retransmission_latency")
        if x["count"] != c["tx_decided_retransmission_packets"]:
            bad.append("%s: %d latency samples, %d retransmissions decided" % (w, x["count"], c["tx_decided_retransmission_packets"]))
        if x["count"] == 0:
            continue
        seen = True
        if x["sum_ns"] < x["count"] * rto:
            bad.append("%s: latencies add up to %d ns, below %d retransmissions of at least %d ns" % (w, x["sum_ns"], x["count"], rto))
        if x["p50_ns"] < rto:
            bad.append("%s: median %d ns below the retransmission timeout %d ns" % (w, x["p50_ns"], rto))
        if x["max_ns"] > s["run_s"] * 1e9:
            bad.append("%s: largest latency %d ns above the run %.3f s" % (w, x["max_ns"], s["run_s"]))
    need(seen, "no retransmission")
    return bad


@check("retry_count_conservation")
def retry_count_conservation(run):
    """Retries per message: one sample for every message that reached an outcome, and after the drain their sum is the retransmissions decided; blocks are part of their messages."""
    bad = []
    for p in run["peers"]:
        rec, c, s = recovery_of(p), C(p), S(p)
        x, blk = rec["retry_count"], rec["block_retry_count"]
        w = p["name"]
        ordered_summary(x, ("p50", "p95", "p99", "p999", "max"), w, bad, "retry_count")
        ordered_summary(blk, ("p50", "p95", "p99", "p999", "max"), w, bad, "block_retry_count")
        outcomes = c["messages_confirmed_received"] + c["messages_timed_out"] + c["messages_peer_restarted"] + other_ended(c)
        if x["count"] != outcomes:
            bad.append("%s: %d retry samples, %d messages reached an outcome" % (w, x["count"], outcomes))
        if x["count"] and not (x["max"] <= x["sum"]):
            bad.append("%s: largest retry count %d above the sum %d" % (w, x["max"], x["sum"]))
        if x["sum"] > c["tx_decided_retransmission_packets"]:
            bad.append("%s: %d retries, %d retransmissions decided" % (w, x["sum"], c["tx_decided_retransmission_packets"]))
        if S(p)["drain_completed"] and G(p)["pending_transmissions"] == 0 and x["sum"] != c["tx_decided_retransmission_packets"]:
            bad.append("%s: retries per message add up to %d, the retransmissions decided are %d" %
                       (w, x["sum"], c["tx_decided_retransmission_packets"]))
        if blk["sum"] > x["sum"] or blk["max"] > x["max"]:
            bad.append("%s: block retries (sum %d, max %d) above those of the messages (%d, %d)" % (w, blk["sum"], blk["max"], x["sum"], x["max"]))
        st = p["s"]["stats"]
        for key in ("retry_count", "block_retry_count"):
            if sum(e["recovery"][key]["sum"] for e in st["peers"]) > rec[key]["sum"]:
                bad.append("%s: the peers' %s add up to more than the instance" % (w, key))
    return bad


@check("recovery_time_bounds")
def recovery_time_bounds(run):
    """No retransmission, no episode; otherwise at least one, each at least one retransmission timeout long and within the run, and no more than there are retransmissions."""
    bad = []
    seen = False
    for p in run["peers"]:
        rec, c, s = recovery_of(p), C(p), S(p)
        x = rec["recovery_time"]
        w = p["name"]
        ordered_summary(x, ("p50_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns"), w, bad, "recovery_time")
        episodes = x["count"] + rec["episodes_unrecovered"]
        retx = c["tx_decided_retransmission_packets"]
        if retx == 0:
            if episodes:
                bad.append("%s: %d recovery episodes without a retransmission" % (w, episodes))
            continue
        seen = True
        rto = rto_ns(p)
        if episodes < 1 or episodes > retx:
            bad.append("%s: %d episodes for %d retransmissions" % (w, episodes, retx))
        if x["count"]:
            if x["sum_ns"] < x["count"] * rto or x["p50_ns"] < rto:
                bad.append("%s: recovery times (sum %d ns, median %d ns) below %d episodes of one timeout %d ns" %
                           (w, x["sum_ns"], x["p50_ns"], x["count"], rto))
            if x["max_ns"] > s["run_s"] * 1e9:
                bad.append("%s: recovery %d ns above the run %.3f s" % (w, x["max_ns"], s["run_s"]))
        if rec["episodes_unrecovered"] > c["messages_timed_out"] + c["messages_peer_restarted"] + other_ended(c):
            bad.append("%s: %d unrecovered episodes, %d messages given up" % (w, rec["episodes_unrecovered"], c["messages_timed_out"]))
    need(seen, "no retransmission")
    return bad


@check("reorder_distance_consistent")
def reorder_distance_consistent(run):
    """One distance for every message that arrived below the highest id seen, each at least 1."""
    bad = []
    for p in run["peers"]:
        rec, c = recovery_of(p), C(p)
        x = rec["reorder_distance"]
        w = p["name"]
        ordered_summary(x, ("p50", "p95", "p99", "p999", "max"), w, bad, "reorder_distance")
        if x["count"] != c["reordered_seen"]:
            bad.append("%s: %d distances, reordered_seen %d" % (w, x["count"], c["reordered_seen"]))
        if x["sum"] < x["count"] or x["max"] > x["sum"]:
            bad.append("%s: distances (count %d, sum %d, max %d) cannot be 1 or more each" % (w, x["count"], x["sum"], x["max"]))
    return bad


@check("late_copies_bounded")
def late_copies_bounded(run):
    """Data that arrives for a message already received or already below the watermark (duplicates_dropped, stale_dropped) comes from a retransmission or a filter copy of the other peers."""
    bad = []
    for p in run["peers"]:
        c = C(p)
        late = c["duplicates_dropped"] + c["stale_dropped"]
        sources = sum(C(q)["tx_decided_retransmission_packets"] + C(q)["filter_duplicated"] for q in run["peers"] if q is not p)
        if late > sources:
            bad.append("%s: %d late copies, the other peers resent %d and duplicated at most %d in all" % (p["name"], late, sources, sources))
    return bad


@check("library_message_conservation")
def library_message_conservation(run):
    """After the drain every message the application gave the library is confirmed, given up, ended by a restart or still pending, and what the senders had confirmed the receivers' applications got."""
    bad = []
    seen = False
    for p in run["peers"]:
        s, c = S(p), C(p)
        if not s["drain_completed"]:
            continue
        seen = True
        accepted = s["tx_messages"] + s["eos_sent"] + s["responses_sent"]
        ended = (c["messages_confirmed_received"] + c["messages_timed_out"] + c["messages_peer_restarted"] + other_ended(c) +
                 G(p)["pending_transmissions"])
        if accepted != ended:
            bad.append("%s: %d messages sent, %d confirmed + %d given up + %d ended by restart + %d pending" %
                       (p["name"], accepted, c["messages_confirmed_received"], c["messages_timed_out"] + other_ended(c),
                        c["messages_peer_restarted"], G(p)["pending_transmissions"]))
    need(seen, "no drained peer")
    if not any(C(p)["messages_timed_out"] or C(p)["messages_peer_restarted"] or other_ended(C(p)) for p in run["peers"]):
        confirmed = total(run, lambda p: C(p)["messages_confirmed_received"])
        delivered = total(run, lambda p: C(p)["messages_delivered"])
        if confirmed != delivered:
            bad.append("the senders had %d messages confirmed, the applications received %d" % (confirmed, delivered))
    return bad


@check("request_recovery_time")
def request_recovery_time(run):
    """After a scripted burst or outage the latest request that took a retransmission timeout completes after the last drop (never negative), not sooner than half a typical round trip, within the run, and the library saw a retransmission."""
    bad = []
    seen = False
    for p in run["peers"]:
        s = S(p)
        if not s["request_recovery_known"]:
            continue
        seen = True
        w = p["name"]
        t = s["request_recovery_ms"]
        if t < 0:
            bad.append("%s: recovery %.3f ms negative: a request that was resent completed before the last drop" % (w, t))
        if 0 < t < s["rtt_us_p50"] / 2000:
            bad.append("%s: recovery %.3f ms below half a typical round trip %.3f ms" % (w, t, s["rtt_us_p50"] / 1000))
        if t > s["run_s"] * 1000:
            bad.append("%s: recovery %.3f ms above the run" % (w, t))
        if s["rtt_us_max"] * 1000 < rto_ns(p):
            bad.append("%s: slowest round trip %.1f us below the retransmission timeout, yet a request is slow" % (w, s["rtt_us_max"]))
        if C(p)["tx_decided_retransmission_packets"] == 0:
            bad.append("%s: a request took a retransmission timeout and nothing was retransmitted" % w)
    need(seen, "no run with a scripted fault in a request/response pattern")
    return bad


# ---- collectors (tools/collect): resources, CPU efficiency, kernel, stability ----------------------------------------

def COL(p):
    c = p.get("collected")
    need(c, "no collectors document")
    return c


def walk_figures(doc, path=""):
    """Every dict of a collectors document with its path."""
    if isinstance(doc, dict):
        yield path or "/", doc
        for k, v in doc.items():
            yield from walk_figures(v, path + "/" + str(k))
    elif isinstance(doc, list):
        for i, v in enumerate(doc):
            yield from walk_figures(v, "%s/%d" % (path, i))


@check("collected_unavailable_is_not_zero")
def collected_unavailable_is_not_zero(run):
    """A figure that could not be collected is `available: false` with a reason and no value, never 0; a figure derived from one is unavailable too."""
    bad = []
    for p in run["peers"]:
        col = COL(p)
        for path, d in walk_figures(col):
            if "available" not in d:
                continue
            where = "%s%s" % (p["name"], path)
            if d["available"] is False:
                if not isinstance(d.get("reason"), str) or not d["reason"]:
                    bad.append("%s: unavailable without a reason" % where)
                extra = set(d) - {"available", "reason", "owner_command", "perf_event_paranoid"}
                if extra:
                    bad.append("%s: unavailable but carries %s" % (where, sorted(extra)))
            elif "reason" in d:
                bad.append("%s: available and has a reason" % where)
        der, perf = col["derived"], col["perf"]
        for name, src in (("cycles_per_message", "cycles"), ("cycles_per_payload_byte", "cycles"), ("instructions_per_message", "instructions")):
            if isinstance(der.get(name), (int, float)) and not (perf.get("available") and perf[src].get("available")):
                bad.append("%s: %s is a number but %s was not collected" % (p["name"], name, src))
        if isinstance(col["allocations"].get("allocations_per_message"), (int, float)) and not col["allocations"]["available"]:
            bad.append("%s: allocations_per_message is a number but the counter is unavailable" % p["name"])
    return bad


@check("rss_consistent")
def rss_consistent(run):
    """Resident memory: the peak is at least every value sampled and at least what the library holds for reassembly."""
    bad = []
    seen = False
    for p in run["peers"]:
        proc = COL(p)["process"]
        if not proc["available"] or "rss_bytes" not in proc:
            continue
        seen = True
        w = p["name"]
        if not 0 < proc["rss_bytes"] <= proc["rss_peak_bytes"]:
            bad.append("%s: rss %s, peak %s" % (w, proc["rss_bytes"], proc["rss_peak_bytes"]))
        for r in proc["series"]:
            if r["rss_bytes"] is not None and r["rss_bytes"] > proc["rss_peak_bytes"]:
                bad.append("%s: a sample of %d bytes above the peak %d" % (w, r["rss_bytes"], proc["rss_peak_bytes"]))
                break
        if S(p)["reassembly_bytes_peak"] > proc["rss_peak_bytes"]:
            bad.append("%s: reassembly held %d bytes, more than the resident peak %d" % (w, S(p)["reassembly_bytes_peak"], proc["rss_peak_bytes"]))
    need(seen, "no resident size collected")
    return bad


@check("thread_cpu_series_consistent")
def thread_cpu_series_consistent(run):
    """Per-thread CPU: grows with time, no thread above one core, threads add up to no more than the process, and the process agrees with the peer's own reading."""
    bad = []
    seen = False
    for p in run["peers"]:
        proc = COL(p)["process"]
        if not proc["available"]:
            continue
        seen = True
        w = p["name"]
        n = len(proc["threads"])
        tick = TICK_S * (n + 1)
        names = {t["name"] for t in proc["threads"]}
        for need_name in ("mdp-send", "mdp-recv"):
            if need_name not in names:
                bad.append("%s: no thread %s among %s" % (w, need_name, sorted(names)))
        if sum(t["cpu_s"] for t in proc["threads"]) > proc["cpu_s"] + tick:
            bad.append("%s: threads add up to %.3f s, the process used %.3f s" % (w, sum(t["cpu_s"] for t in proc["threads"]), proc["cpu_s"]))
        for t in proc["threads"]:
            if t["cpu_s"] > proc["observed_s"] + TICK_S + proc["interval_s"]:
                bad.append("%s: thread %s used %.3f s in %.3f s" % (w, t["name"], t["cpu_s"], proc["observed_s"]))
            if abs(t["user_s"] + t["system_s"] - t["cpu_s"]) > 1e-9:
                bad.append("%s: thread %s: user + system != cpu" % (w, t["name"]))
        rows = proc["series"]
        if any(b["t_s"] <= a["t_s"] or b["cpu_s"] < a["cpu_s"] for a, b in zip(rows, rows[1:])):
            bad.append("%s: time or process CPU does not grow in the series" % w)
        for t in proc["threads"]:
            v = [r["threads"][str(t["tid"])] for r in rows if str(t["tid"]) in r["threads"]]
            if any(b < a for a, b in zip(v, v[1:])):
                bad.append("%s: CPU of thread %s goes backwards" % (w, t["name"]))
        # the peer's own reading (getrusage at the end of its run) against the last sample: sampled up to an interval before exit
        s = S(p)
        own = s["cpu_user_s"] + s["cpu_system_s"]
        slack = 4 * TICK_S + 0.15 * max(own, proc["cpu_s"]) + 2 * proc["interval_s"] * n
        if abs(own - proc["cpu_s"]) > slack:
            bad.append("%s: process CPU %.3f s collected, %.3f s by the peer itself (slack %.3f)" % (w, proc["cpu_s"], own, slack))
        if s["cpu_threads_known"]:
            for key, name in (("cpu_recv_thread_s", "mdp-recv"), ("cpu_send_thread_s", "mdp-send")):
                mine = sum(t["cpu_s"] for t in proc["threads"] if t["name"] == name)
                if abs(mine - s[key]) > 4 * TICK_S + 0.15 * max(mine, s[key]) + 2 * proc["interval_s"]:
                    bad.append("%s: %s %.3f s collected, %.3f s by the peer" % (w, name, mine, s[key]))
    need(seen, "no per-thread CPU collected")
    return bad


@check("context_switches_consistent")
def context_switches_consistent(run):
    """Context switches: whole numbers that add up over the threads, and a process that exchanged datagrams has switched."""
    bad = []
    seen = False
    for p in run["peers"]:
        proc = COL(p)["process"]
        if not proc["available"]:
            continue
        seen = True
        w = p["name"]
        for k in ("voluntary_ctxt_switches", "involuntary_ctxt_switches"):
            if not isinstance(proc[k], int) or proc[k] < 0:
                bad.append("%s: %s = %r" % (w, k, proc[k]))
            elif proc[k] != sum(t[k] for t in proc["threads"]):
                bad.append("%s: %s is not the sum over the threads" % (w, k))
        if C(p)["tx_packets"] + C(p)["rx_packets"] > 0 and proc["voluntary_ctxt_switches"] + proc["involuntary_ctxt_switches"] == 0:
            bad.append("%s: datagrams were exchanged and no context switch was counted" % w)
        recv = [t for t in proc["threads"] if t["name"] == "mdp-recv"]
        if recv and IO(p)["recvmmsg_calls"] > 0 and proc["voluntary_ctxt_switches"] == 0:
            bad.append("%s: the receiver thread made %d calls and never blocked" % (w, IO(p)["recvmmsg_calls"]))
    need(seen, "no context switches collected")
    return bad


@check("socket_drops_consistent")
def socket_drops_consistent(run):
    """Kernel drops are datagrams sent and not received, so they never exceed the datagrams lost; the host's UDP counters cover everything the run sent and received."""
    need(run["closed"], "other traffic on the sockets")
    bad = []
    seen = False
    drops = 0
    for p in run["peers"]:
        s = COL(p)["sockets"]
        if s["available"]:
            seen = True
            drops += s["drops"]
            if s["drops"] != sum(x["drops"] for x in s["sockets"]) or any(x["drops"] < 0 for x in s["sockets"]):
                bad.append("%s: socket drops %d do not add up" % (p["name"], s["drops"]))
    need(seen, "no socket drops collected")
    tx, rx = total(run, lambda p: C(p)["tx_packets"]), total(run, lambda p: IO(p)["recvmmsg_datagrams"])
    if drops > max(tx - rx, 0):
        bad.append("kernel drops %d exceed the datagrams lost, %d sent and %d received" % (drops, tx, rx))
    host = COL(run["peers"][0])["kernel"]
    if host["udp"]["available"]:
        u = host["udp"]
        for k, v in u.items():
            if isinstance(v, int) and not isinstance(v, bool) and v < 0:
                bad.append("host counter %s went backwards by %d" % (k, -v))
        if drops > u["in_errors"]:
            bad.append("sockets dropped %d datagrams, the host counted %d UdpInErrors" % (drops, u["in_errors"]))
        if u["rcvbuf_errors"] > u["in_errors"]:
            bad.append("UdpRcvbufErrors %d above UdpInErrors %d" % (u["rcvbuf_errors"], u["in_errors"]))
        if u["out_datagrams"] < tx:
            bad.append("the run sent %d datagrams, the host counted %d UdpOutDatagrams" % (tx, u["out_datagrams"]))
        if u["in_datagrams"] < rx:
            bad.append("the run received %d datagrams, the host counted %d UdpInDatagrams" % (rx, u["in_datagrams"]))
    ip = host["ip"]
    if ip["available"] and any(isinstance(v, int) and v < 0 for v in ip.values()):
        bad.append("an IP fragmentation counter went backwards")
    return bad


@check("kernel_shares_consistent")
def kernel_shares_consistent(run):
    """Softirq shares are ratios of counts of the same window, IP fragments are at least the datagrams fragmented, and no socket queue holds much more than its receive buffer."""
    bad = []
    seen = False
    for p in run["peers"]:
        col = COL(p)
        w = p["name"]
        k = col["kernel"]
        sirq = k["softirq"]
        if sirq["available"]:
            seen = True
            if sirq["net_rx"] < 0 or sirq["net_tx"] < 0 or sirq["net_rx"] + sirq["net_tx"] > sirq["total"]:
                bad.append("%s: softirq NET_RX %d + NET_TX %d of %d" % (w, sirq["net_rx"], sirq["net_tx"], sirq["total"]))
            share = sirq["net_rx_share"]
            if isinstance(share, (int, float)):
                if not 0 <= share <= 1 or not close(share * sirq["total"], sirq["net_rx"], rel=1e-9):
                    bad.append("%s: NET_RX share %.4f of %d is not %d" % (w, share, sirq["total"], sirq["net_rx"]))
            elif sirq["total"] > 0:
                bad.append("%s: softirqs ran and the share is unavailable" % w)
        ip = k["ip"]
        if ip["available"] and isinstance(ip["frag_creates"], int) and ip["frag_creates"] < ip["frag_oks"]:
            bad.append("%s: %d fragments for %d datagrams fragmented" % (w, ip["frag_creates"], ip["frag_oks"]))
        if ip["available"] and isinstance(ip["reasm_reqds"], int) and ip["reasm_oks"] > ip["reasm_reqds"]:
            bad.append("%s: %d datagrams reassembled from %d fragments" % (w, ip["reasm_oks"], ip["reasm_reqds"]))
        s = col["sockets"]
        if s["available"]:
            seen = True
            limit = p["s"]["stats"]["socket"]["socket_receive_buffer"] + 64 * 1024  # an skb in flight may overshoot
            for x in s["sockets"]:
                if x["rx_queue_peak"] > limit:
                    bad.append("%s: receive queue of %d bytes in a socket with a buffer of %d" % (w, x["rx_queue_peak"], limit - 64 * 1024))
            ss = s.get("ss", {})
            if ss.get("available") and ss["recv_q_peak"] > limit:
                bad.append("%s: ss Recv-Q %d above the buffer" % (w, ss["recv_q_peak"]))
    need(seen, "no kernel counters collected")
    return bad


@check("efficiency_figures_consistent")
def efficiency_figures_consistent(run):
    """Per-core and per-message figures come from one set of counts: messages per CPU second times CPU per message is a second; cycles per message times messages is the per-byte figure times the bytes; datagrams per call is datagrams over calls."""
    bad = []
    seen = False
    for p in run["peers"]:
        d, s = COL(p)["derived"], S(p)
        w = p["name"]
        seen = True
        if d["messages"] != s["tx_messages"] + s["rx_verified"]:
            bad.append("%s: derived messages %d != tx_messages + rx_verified" % (w, d["messages"]))
        if d["payload_bytes"] != s["tx_payload_bytes"] + s["rx_verified_bytes"]:
            bad.append("%s: derived payload bytes disagree with the summary" % w)
        mpc = d["messages_per_cpu_s"]
        if isinstance(mpc, (int, float)):
            if not close(mpc * s["cpu_ns_per_msg"], 1e9, rel=1e-9):
                bad.append("%s: messages_per_cpu_s %.1f x cpu_ns_per_msg %.1f is not 1e9" % (w, mpc, s["cpu_ns_per_msg"]))
        elif s["cpu_ns_per_msg"] > 0:
            bad.append("%s: the peer has CPU per message and the per-core figure is unavailable" % w)
        for k in ("sendmmsg", "recvmmsg"):
            v = d[k + "_datagrams_per_call"]
            io = IO(p)
            if io[k + "_calls"] and (not isinstance(v, (int, float)) or not close(v * io[k + "_calls"], io[k + "_datagrams"])):
                bad.append("%s: %s datagrams per call %r, counters say %d / %d" % (w, k, v, io[k + "_datagrams"], io[k + "_calls"]))
            if isinstance(v, (int, float)) and v < 1:
                bad.append("%s: %s datagrams per call %.3f below 1" % (w, k, v))
        perf = COL(p)["perf"]
        if perf["available"]:
            cyc, ins = perf["cycles"], perf["instructions"]
            if cyc["available"]:
                if d["messages"] > 0 and not close(d["cycles_per_message"] * d["messages"], cyc["value"], rel=1e-9):
                    bad.append("%s: cycles per message x messages != cycles" % w)
                if d["payload_bytes"] > 0 and not close(d["cycles_per_payload_byte"] * d["payload_bytes"], cyc["value"], rel=1e-9):
                    bad.append("%s: cycles per byte x bytes != cycles" % w)
                if cyc["value"] <= 0:
                    bad.append("%s: no cycles counted" % w)
            if cyc["available"] and ins["available"] and not close(d["instructions_per_cycle"] * cyc["value"], ins["value"], rel=1e-9):
                bad.append("%s: instructions per cycle x cycles != instructions" % w)
    need(seen, "no run")
    return bad


@check("stability_figures_consistent")
def stability_figures_consistent(run):
    """Rate variance and stalls recomputed from the CSV time series agree with the collected figures."""
    bad = []
    seen = False
    for p in run["peers"]:
        st = COL(p)["stability"]
        rows = series_rows(p)
        if not st["available"] or len(rows) < 3:
            continue
        seen = True
        w = p["name"]
        t = [float(r["t_ms"]) for r in rows]
        if st["intervals"] != len(rows) - 1:
            bad.append("%s: %d intervals for %d rows" % (w, st["intervals"], len(rows)))
        for k in ("tx_packets", "rx_packets", "messages_delivered"):
            v = [int(r[k]) for r in rows]
            rates = [(b - a) / ((tb - ta) / 1000.0) for a, b, ta, tb in zip(v, v[1:], t, t[1:])]
            mean = statistics.fmean(rates)
            got = st[k + "_cv"]
            if mean > 0 and isinstance(got, (int, float)):
                want = statistics.pstdev(rates) / mean
                if not close(got, want, rel=1e-9, absolute=1e-12) or got < 0:
                    bad.append("%s: %s CV %.6f, recomputed %.6f" % (w, k, got, want))
            elif mean > 0:
                bad.append("%s: %s advanced and its CV is unavailable" % (w, k))
            elif isinstance(got, (int, float)):
                bad.append("%s: %s did not advance and has a CV" % (w, k))
        stalled = [i for i in range(len(rows) - 1)
                   if rows[i + 1]["rx_packets"] == rows[i]["rx_packets"] and rows[i + 1]["tx_packets"] == rows[i]["tx_packets"]
                   and int(rows[i]["pending_transmissions"]) > 0 and int(rows[i + 1]["pending_transmissions"]) > 0]
        if st["stall_intervals"] != len(stalled):
            bad.append("%s: %d stalled intervals, recomputed %d" % (w, st["stall_intervals"], len(stalled)))
        if (st["stall_intervals"] == 0) != (st["longest_stall_ms"] == 0):
            bad.append("%s: %d stalls with a longest of %.1f ms" % (w, st["stall_intervals"], st["longest_stall_ms"]))
        if st["longest_stall_ms"] > t[-1] - t[0] + 1e-6:
            bad.append("%s: a stall longer than the series" % w)
    need(seen, "no time series with a stability figure")
    return bad


@check("allocations_per_message_consistent")
def allocations_per_message_consistent(run):
    """With the counting allocator: every message costs at least one allocation, the bytes allocated cover the payload the process handled, and the per-message figure is the total over the messages."""
    bad = []
    seen = False
    for p in run["peers"]:
        a = COL(p)["allocations"]
        if not a["available"]:
            continue
        seen = True
        d = COL(p)["derived"]
        w = p["name"]
        if a["deallocations"] > a["allocations"]:
            bad.append("%s: %d deallocations for %d allocations" % (w, a["deallocations"], a["allocations"]))
        if "allocations_per_message" not in a:
            bad.append("%s: no per-message figure for %d messages" % (w, d["messages"]))
            continue
        if not close(a["allocations_per_message"] * d["messages"], a["allocations"], rel=1e-9):
            bad.append("%s: allocations per message x messages != allocations" % w)
        if a["allocations"] < d["messages"]:
            bad.append("%s: %d allocations for %d messages" % (w, a["allocations"], d["messages"]))
        if a["allocated_bytes"] < d["payload_bytes"]:
            bad.append("%s: %d bytes allocated for %d bytes of payload handled" % (w, a["allocated_bytes"], d["payload_bytes"]))
    need(seen, "the allocation counter was not preloaded")
    return bad


def predicate_cases():
    """Good and violating example for every predicate check: (id, good args, bad args)."""
    return [
        ("predicate_retransmitted_share", (10_400, 104_000, 0.1), (673 * 1044, 7_550_000, 0.001146)),
    ]
