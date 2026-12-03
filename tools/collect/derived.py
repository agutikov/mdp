"""Metrics derived from the collectors' figures and the peer's summary.

Messages are the peer's load messages sent plus received (`tx_messages + rx_verified`), payload bytes likewise, the
definition of the peer's own CPU per message; here over the whole life of the process, for figures (cycles) that
cannot be taken over a window.
"""
import common


def per(value, count):
    return value / count if count > 0 else None


def messages_of(summary):
    return summary["tx_messages"] + summary["rx_verified"], summary["tx_payload_bytes"] + summary["rx_verified_bytes"]


def derive(summary, perf):
    """The `derived` section."""
    msgs, payload = messages_of(summary)
    out = common.ok(messages=msgs, payload_bytes=payload)
    ns = summary.get("cpu_ns_per_msg", 0)
    if ns and ns > 0:
        out["messages_per_cpu_s"] = 1e9 / ns  # N / (U + S) over the window: the inverse of CPU per message
        out["cpu_window_basis"] = summary.get("window_basis")
    else:
        out["messages_per_cpu_s"] = common.unavailable("the peer reported no CPU per message (no window or no messages)")
    io = summary.get("stats", {}).get("io")
    for k in ("sendmmsg", "recvmmsg"):
        calls = io.get(k + "_calls") if io else None
        out[k + "_datagrams_per_call"] = (io[k + "_datagrams"] / calls if calls
                                          else common.unavailable("no %s call was made" % k))
    if not perf.get("available"):
        for k in ("cycles_per_message", "cycles_per_payload_byte", "instructions_per_message", "instructions_per_cycle"):
            out[k] = common.unavailable("hardware counters: " + perf.get("reason", "not collected"))
        return out
    cyc, ins = perf["cycles"], perf["instructions"]
    scope = perf["scope"]
    out["counter_scope"] = scope
    if cyc["available"] and msgs > 0 and payload > 0:
        out["cycles_per_message"] = cyc["value"] / msgs
        out["cycles_per_payload_byte"] = cyc["value"] / payload
    else:
        why = "no cycles counter: " + cyc.get("reason", "") if not cyc["available"] else "no messages"
        out["cycles_per_message"] = common.unavailable(why)
        out["cycles_per_payload_byte"] = common.unavailable(why)
    if ins["available"] and msgs > 0:
        out["instructions_per_message"] = ins["value"] / msgs
    else:
        out["instructions_per_message"] = common.unavailable("no instructions counter" if not ins["available"] else "no messages")
    if cyc["available"] and ins["available"] and cyc["value"] > 0:
        out["instructions_per_cycle"] = ins["value"] / cyc["value"]
    else:
        out["instructions_per_cycle"] = common.unavailable("needs both counters")
    return out
