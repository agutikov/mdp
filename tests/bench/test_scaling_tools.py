#!/usr/bin/env python3
"""test_scaling_tools.py: tools/bench/scaling.py on synthetic run records worked out by hand. Counts only: no timing.

  * the utilization of a thread is its CPU seconds over the seconds it was watched; of the budget the CPU of all processes over CPUs times the longest observation
  * the first saturated resource is the highest of them when it is at or above 0.85, otherwise none, and the second is named
  * the sources' rates add up, the jain index and the smallest and largest source over the mean are those of the rates
  * the peer table of the responder: peers at the end and at most, pending confirmations at most and at the end, summed over the responders
  * runs under two profiles make two points, never one
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import scaling  # noqa: E402

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what)


BASE = {"tx_packets": 50, "tx_confirmation_bytes": 100, "retransmissions_data": 0, "blocks_duplicate": 0}


def proc(threads, observed=10.0):
    return {"available": True, "observed_s": observed, "cpu_s": sum(t[1] for t in threads),
            "threads": [{"name": n, "cpu_s": c} for n, c in threads]}


def peer(name, rate, threads, role="both", variant_tool="mdp_peer", series=None, peer_count=0, counters=None):
    summ = {"role": role, "msgs_per_s": rate, "tool": variant_tool, "cpu_user_s": sum(t[1] for t in threads), "cpu_system_s": 0.0, "requests_sent": int(rate * 10),
            "tx_messages": int(rate * 10), "stats": {"peer_count": peer_count, "counters": dict(BASE, **(counters or {}))}}
    return {"name": name, "summary": summ, "collectors": {"process": proc(threads), "sockets": {"available": True, "drops": 0}},
            "verdicts": {"verdicts": {}, "evidence": {"series": series or []}}}


def record(profile="balanced", rates=(1000.0, 3000.0), resp_threads=(("mdp-recv", 2.0), ("mdp-send", 9.0)), budget=4):
    peers = [peer("req%d" % (i + 1), r, [("mdp-recv", 1.0), ("mdp-send", 1.0)]) for i, r in enumerate(rates)]
    series = [{"peers": 1, "pending_confirmations": 10, "rss_bytes": 2 * 1048576}, {"peers": 2, "pending_confirmations": 30, "rss_bytes": 5 * 1048576},
              {"peers": 2, "pending_confirmations": 20, "rss_bytes": 4 * 1048576}]
    peers.append(peer("resp", sum(rates), list(resp_threads), role="receiver", series=series, peer_count=2,
                      counters={"messages_received": 100, "tx_confirmation_packets": 25, "peers_evicted": 1, "rx_queue_full": 3}))
    return {"peers": peers, "fingerprint": {"power": {"platform_profile": profile, "ac_online": True}, "cpu": {"governor": {"powersave": 32}, "logical_cpus": 32}},
            "bench": {"variant": "unoptimized", "class": "reqresp", "value": 2, "cpu_budget": budget}}


def test_figures():
    f = scaling.figures(record())
    check(f["achieved"] == 4000.0 and f["per_source"] == 2000.0, "rates add, the mean is per source: %r" % ((f["achieved"], f["per_source"]),))
    check(abs(f["jain"] - 16e6 / (2 * 10e6)) < 1e-12, "jain of 1000 and 3000: 4000^2 / (2 x 10 000 000) = 0.8: %r" % f["jain"])
    check(f["lo"] == 0.5 and f["hi"] == 1.5, "smallest and largest over the mean 2000: %r" % ((f["lo"], f["hi"]),))
    # CPU: requesters 2 s each, responder 11 s: 15 s over 4 CPUs x 10 s
    check(abs(f["budget"] - 15.0 / 40.0) < 1e-12, "budget utilization 15 / 40: %r" % f["budget"])
    check(f["send"] == 0.9 and f["recv"] == 0.2, "the busiest library send thread 9 s of 10 and receive 2 s: %r" % ((f["send"], f["recv"]),))
    check(f["top"] == (0.9, "resp/mdp-send"), "the highest utilization is the responder's send thread, 0.9: %r" % (f["top"],))
    check(f["second"][1] == "CPU budget" and abs(f["second"][0] - 0.375) < 1e-12, "the second is the budget, 0.375: %r" % (f["second"],))
    check(f["peers_end"] == 2 and f["peers_peak"] == 2 and f["pend_peak"] == 30 and f["pend_end"] == 20, "peer table and pending confirmations of the responder: %r" % f)
    check(f["rss"] == 5.0 and f["conf_dgrams"] == 0.25 and f["evicted"] == 1 and f["rxq"] == 3, "resident size peak, 25 confirmation datagrams over 100 messages, evictions, refusals: %r" % f)
    text, second = scaling.saturation_text([f])
    check(text.startswith("saturated: resp/mdp-send 0.90"), "0.90 is at or above 0.85: %s" % text)
    g = scaling.figures(record(resp_threads=(("mdp-recv", 2.0), ("mdp-send", 5.0))))
    text, second = scaling.saturation_text([g])
    check(text.startswith("none (highest: resp/mdp-send 0.50)"), "0.50 is not saturated, the highest is named: %s" % text)
    check(second.startswith("CPU budget") or second.startswith("resp/mdp-recv"), "a second is named: %s" % second)


def test_states_are_points():
    figs = [scaling.figures(record(profile=p)) for p in ("balanced", "performance")]
    check(figs[0]["state"] != figs[1]["state"], "the state names the profile: %r" % ([x["state"] for x in figs],))
    check("profile=balanced, governor=powersave" == figs[0]["state"] and "profile=performance, governor=powersave" == figs[1]["state"], "the profile and the governor are read from the fingerprint: %r" % ([x["state"] for x in figs],))
    rec = record()
    rec["fingerprint"]["power"]["ac_online"] = False
    check("NOT on mains" in scaling.figures(rec)["state"], "a run off mains says so")


def main():
    test_figures()
    test_states_are_points()
    check(scaling.med([None, 2, 4]) == 3 and scaling.med([None]) is None, "median skips the missing")
    if failures:
        print("test_scaling_tools: %d FAILED" % len(failures))
        return 1
    print("test_scaling_tools: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
