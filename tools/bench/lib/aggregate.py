"""Raw runs to points: read runs/<sweep>/<run-id>/, say what each run is worth, aggregate the runs that count.

A run folder is read for what the report needs (the fields named in SUMMARY_FIELDS, the `bench` section, the verdicts and the
fingerprint); nothing is validated beyond that, nothing is guessed. Every folder ends in exactly one of:

  used       its numbers enter the medians (a result; in orientation mode also a run whose only flags are the power state
             and the quick override, labelled orientation only)
  excluded   a complete run with a flag or a failed verdict: listed with the reasons, never in a median
  not run    refused, failed, incomplete or still running: listed with the reason of its status
  damaged    complete but its record is missing, unreadable or lacks what the report reads: listed, and the report fails

The rule for a result is the strictest of the stage: a run with ANY flag is excluded (the sweep's `eligibility.require` decides
only what the runner calls eligible), and so is a run whose verdicts failed; the power state and the quick override are the
two flags orientation mode tolerates.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import spread  # noqa: E402

# What the report reads of a peer's summary (docs/peer-summary.md); tests hold that each is a field of the summary schema.
SUMMARY_FIELDS = ("role", "msgs_per_s", "payload_gbytes_per_s", "tx_messages", "rx_messages", "requests_sent", "responses_sent",
                  "tx_payload_bytes", "cpu_user_s", "cpu_system_s", "rtt_count", "rtt_us_p50", "rtt_us_p99", "rtt_us_p999")
BENCH_FIELDS = ("run_id", "sweep", "class", "variant", "parameter", "value", "repeat", "flags", "eligible", "orientation_only",
                "orientation_reasons", "quick")
# The flags of a run that is orientation only: tolerated, and labelled, in orientation mode (a run taken beside other items of the suite is never a result either).
ORIENTATION_FLAGS = ("power_state", "quick_override", "parallel_override", "cpu_overcommit")
CLASSES = ("reqresp", "iops", "bulk")
# (name, unit, what it is) of the metrics of a point, in the order of the tables.
METRICS = (
    ("messages_per_s", "msg/s", "messages (requests) per second, the load sources summed"),
    ("payload_gbytes_per_s", "GB/s", "payload gigabytes per second, the load sources summed"),
    ("rtt_p50_us", "us", "round trip, median (the worst load source)"),
    ("rtt_p99_us", "us", "round trip, 99th percentile (the worst load source)"),
    ("rtt_p999_us", "us", "round trip, 99.9th percentile (the worst load source)"),
    ("cpu_ns_per_unit", "ns", "CPU of every process (user + system) per request (reqresp) or per message"),
    ("cpu_ns_per_byte", "ns", "CPU of every process per payload byte the load sources sent"),
)
PRIMARY = {"reqresp": "messages_per_s", "iops": "messages_per_s", "bulk": "payload_gbytes_per_s"}
UNIT_WORD = {"reqresp": "request", "iops": "message", "bulk": "message"}
LOAD_ROLES = ("sender", "both")


class Damaged(Exception):
    pass


def number(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def read_json(path):
    try:
        with open(path) as f:
            return json.load(f)
    except OSError as e:
        raise Damaged("%s: %s" % (os.path.basename(path), e.strerror or e))
    except ValueError as e:
        raise Damaged("%s is not valid JSON (%s)" % (os.path.basename(path), e))


def run_metrics(record, klass):
    """{metric: number or None} of one run record. Raises Damaged when the record lacks what a metric is made of."""
    peers = record["peers"]
    if not isinstance(peers, list) or not peers:
        raise Damaged("the record has no peers")
    loads = []
    for p in peers:
        if not isinstance(p, dict) or not isinstance(p.get("name"), str) or not isinstance(p.get("summary"), dict):
            raise Damaged("a peer entry has no name or no summary")
        s = p["summary"]
        for k in SUMMARY_FIELDS:
            if k not in s:
                raise Damaged("peer %s: the summary has no field %s" % (p["name"], k))
            if k != "role" and not number(s[k]):
                raise Damaged("peer %s: summary field %s is not a number" % (p["name"], k))
        if s["role"] in LOAD_ROLES and p["name"] != "xfer":
            loads.append(s)   # a load source whose rate is 0 made no progress in the window (an outage as long as the window): a measured 0, not a broken record (F-058)
    if not loads:
        raise Damaged("no load source (a peer of role sender or both) in the record")
    out = {"messages_per_s": sum(s["msgs_per_s"] for s in loads), "payload_gbytes_per_s": sum(s["payload_gbytes_per_s"] for s in loads)}
    for name, key in (("rtt_p50_us", "rtt_us_p50"), ("rtt_p99_us", "rtt_us_p99"), ("rtt_p999_us", "rtt_us_p999")):
        with_rtt = [s[key] for s in loads if s["rtt_count"] > 0]
        out[name] = max(with_rtt) if with_rtt else None
    counted = [p["summary"] for p in peers if p["name"] != "xfer"]
    cpu_s = sum(s["cpu_user_s"] + s["cpu_system_s"] for s in counted)
    units = sum(s["requests_sent"] if klass == "reqresp" else s["tx_messages"] for s in counted)
    sent_bytes = sum(s["tx_payload_bytes"] for s in loads)
    out["cpu_ns_per_unit"] = cpu_s * 1e9 / units if units > 0 and cpu_s > 0 else None
    out["cpu_ns_per_byte"] = cpu_s * 1e9 / sent_bytes if sent_bytes > 0 and cpu_s > 0 else None
    return out


def fingerprint_of(record):
    """The one-line summary and the fields of a record's fingerprint; what two runs on the same host and build share."""
    fp = record["fingerprint"]
    if not isinstance(fp, dict):
        raise Damaged("the fingerprint is not a section")

    def get(*path):
        x = fp
        for k in path:
            if not isinstance(x, dict) or k not in x:
                return None
            x = x[k]
        return x
    cpu = fp.get("cpu") if isinstance(fp.get("cpu"), dict) else {}
    gov = cpu.get("governor")
    governor = ", ".join("%s x%d" % (k, gov[k]) for k in sorted(gov)) if isinstance(gov, dict) else "unavailable"
    power = fp.get("power") if isinstance(fp.get("power"), dict) else {}
    ac = power.get("ac_online")
    opts = get("build", "options") or {}
    san = opts.get("b_sanitize") or []
    build = "%s O%s%s" % (opts.get("buildtype", "?"), opts.get("optimization", "?"), (" sanitize " + ",".join(san)) if san else "") \
        if opts else "unavailable"
    mtus = []
    for name, itf in sorted((fp.get("interfaces") or {}).items()):
        if isinstance(itf, dict) and number(itf.get("mtu")):
            mtus.append("%s mtu %d" % (name, itf["mtu"]))
    fields = [
        ("kernel", get("kernel", "release") or "unavailable"),
        ("cpu", "%s, %s logical" % (cpu.get("model", "unavailable"), cpu.get("logical_cpus", "?"))),
        ("governor", governor),
        ("power", "profile %s, mains %s" % (power.get("platform_profile", "unavailable"), {True: "on", False: "off"}.get(ac, "unavailable"))),
        ("build", build),
        ("interfaces", ", ".join(mtus) if mtus else "unavailable"),
        ("label", fp.get("label") or "none"),
    ]
    tools = fp.get("tools")
    if isinstance(tools, dict) and tools:
        fields.append(("tools", ", ".join("%s: %s" % (k, tools[k]) for k in sorted(tools))))
    text = "; ".join("%s %s" % (k, v) for k, v in fields if k != "label")
    return {"text": text, "fields": fields}


def commit_of(record):
    g = record["fingerprint"].get("git") if isinstance(record.get("fingerprint"), dict) else None
    if not isinstance(g, dict) or not isinstance(g.get("commit"), str):
        raise Damaged("the fingerprint has no git commit")
    return g["commit"], g.get("dirty")


def check_bench(b, folder_sweep):
    if not isinstance(b, dict):
        raise Damaged("the record has no bench section (a run taken by hand is not a point of a sweep)")
    for k in BENCH_FIELDS:
        if k not in b:
            raise Damaged("the bench section has no field %s" % k)
    if not isinstance(b["flags"], list) or not all(isinstance(f, dict) and "flag" in f for f in b["flags"]):
        raise Damaged("bench.flags is not a list of flags")
    if b["sweep"] != folder_sweep:
        raise Damaged("the run says it belongs to sweep %s, its folder is of %s" % (b["sweep"], folder_sweep))
    if b["class"] not in CLASSES:
        raise Damaged("unknown class %r" % (b["class"],))
    if not isinstance(b["repeat"], int) or isinstance(b["repeat"], bool):
        raise Damaged("bench.repeat is not an integer")


def judge(b, record, orientation_mode):
    """(kind, reasons, orientation_only): kind used or excluded; reasons say why a run is not a plain result."""
    reasons = []
    flags = b["flags"]
    orientation = bool(b["orientation_only"]) or b["quick"] is not None
    for f in flags:
        if f["flag"] in ORIENTATION_FLAGS and orientation_mode:
            continue
        reasons.append(("%s: %s" % (f["flag"], f.get("detail", ""))).rstrip(": "))
    if record is not None:
        failed = record["verdicts"].get("failed") if isinstance(record.get("verdicts"), dict) else None
        if failed and not any(f["flag"] == "verdict_failed" for f in flags):
            reasons.append("verdict_failed: " + ", ".join(failed))
    if not flags and not b["eligible"]:
        reasons.append("not eligible as recorded (no flag says why)")
    if orientation and not orientation_mode and not any(f["flag"] in ORIENTATION_FLAGS for f in flags):
        reasons.append("orientation only: " + ("; ".join(b["orientation_reasons"]) or "recorded as such"))
    return ("excluded" if reasons else "used"), reasons, orientation


def read_run(sweep, folder, path, orientation_mode):
    """One info dict per run folder. Never raises: a folder that cannot be read is `damaged` with the reason."""
    info = {"folder": folder, "state": None, "kind": None, "reasons": [], "bench": None, "metrics": None, "fingerprint": None,
            "commit": None, "orientation": False}
    st = None
    try:
        st = read_json(os.path.join(path, "status.json"))
        info["state"] = st.get("state") if isinstance(st, dict) else None
    except Damaged as e:
        info.update(kind="damaged", reasons=["status: %s" % e])
        return info
    if info["state"] != "complete":
        info.update(kind="not run", reasons=["%s: %s" % (info["state"], (st.get("reason") or "no reason recorded"))])
        # a refused or failed run may still carry the bench section; the point it belongs to is what is shown
        try:
            b = read_json(os.path.join(path, "bench.json"))
            check_bench(b, sweep)
            info["bench"] = b
        except Damaged:
            pass
        return info
    try:
        rpath = os.path.join(path, "run.json")
        if not os.path.exists(rpath):
            if not os.path.exists(os.path.join(path, "bench.json")):
                raise Damaged("run.json is missing")
            b = read_json(os.path.join(path, "bench.json"))  # the original has no record, only its bench section
            check_bench(b, sweep)
            info["bench"] = b
            kind, reasons, orient = judge(b, None, orientation_mode)
            if b["variant"] != "original":
                raise Damaged("run.json is missing")
            if kind == "used":
                reasons.append("no run record: packets per second only, never in a median")
            info.update(kind="excluded", reasons=reasons, orientation=orient)
            return info
        record = read_json(rpath)
        if not isinstance(record, dict):
            raise Damaged("run.json is not an object")
        for k in ("bench", "peers", "verdicts", "fingerprint"):
            if k not in record:
                raise Damaged("run.json has no %s section" % k)
        b = record["bench"]
        check_bench(b, sweep)
        info["bench"] = b
        info["metrics"] = run_metrics(record, b["class"])
        info["fingerprint"] = fingerprint_of(record)
        commit, dirty = commit_of(record)
        info["commit"] = commit
        kind, reasons, orient = judge(b, record, orientation_mode)
        info.update(kind=kind, reasons=reasons, orientation=orient)
    except Damaged as e:
        info.update(kind="damaged", reasons=[str(e)])
    except (KeyError, TypeError, AttributeError) as e:
        info.update(kind="damaged", reasons=["the record is not shaped as the report reads it (%s: %s)" % (type(e).__name__, e)])
    return info


def read_sweep(runs_dir, sweep, orientation_mode):
    base = os.path.join(runs_dir, sweep)
    runs = []
    for name in sorted(os.listdir(base)):
        path = os.path.join(base, name)
        if name.startswith("_") or not os.path.isdir(path):
            continue
        runs.append(read_run(sweep, name, path, orientation_mode))
    return runs


# ---------------------------------------------------------------------------------------------------------------- values
def value_key(v):
    """Order of the values of a varied parameter: None (native), numbers ascending, strings, lists."""
    if v is None:
        return (0, 0, "")
    if number(v):
        return (1, v, "")
    if isinstance(v, list):
        return (3, 0, json.dumps(v))
    return (2, 0, str(v))


def human_bytes(n):
    for unit, size in (("GiB", 1 << 30), ("MiB", 1 << 20), ("KiB", 1 << 10)):
        if n >= size and n % size == 0:
            return "%d%s" % (n // size, unit)
    return "%dB" % n


BYTE_PARAMS = ("size", "sockbuf", "transfer", "tcp_buffer", "block_size")


def value_text(param, v):
    if v is None:
        return "native"
    if isinstance(v, list):
        return "/".join(value_text(param, x) for x in v)
    if number(v):
        if param in BYTE_PARAMS and float(v).is_integer() and v > 0:
            return human_bytes(int(v))
        return "%g" % v
    return str(v)


# --------------------------------------------------------------------------------------------------------------- statistics
def stats_of(values):
    """median, min, max, q1, q3 of a list of numbers (linear-interpolation quartiles, as tools/bench/lib/spread.py)."""
    v = sorted(values)
    return {"median": spread.median(v), "min": v[0], "max": v[-1], "q1": spread.quantile(v, 0.25), "q3": spread.quantile(v, 0.75), "n": len(v)}


def aggregate(runs):
    """{(variant, value-json): point} for every run that has a bench section; a point counts the runs of every kind."""
    points = {}
    for r in runs:
        b = r["bench"]
        if b is None:
            continue
        key = (b["variant"], json.dumps(b["value"], sort_keys=True))
        p = points.setdefault(key, {"variant": b["variant"], "value": b["value"], "runs": [], "used": [], "excluded": [], "not_run": []})
        p["runs"].append(r)
        {"used": p["used"], "excluded": p["excluded"], "not run": p["not_run"]}.get(r["kind"], []).append(r)
    for p in points.values():
        p["stats"] = {}
        for name, _unit, _what in METRICS:
            vals = [r["metrics"][name] for r in p["used"] if r["metrics"][name] is not None]
            if vals:
                p["stats"][name] = stats_of(vals)
        p["orientation"] = any(r["orientation"] for r in p["used"])
        p["status"] = "no numbers" if not p["used"] else ("orientation only" if p["orientation"] else "result")
        p["commits"] = sorted({r["commit"][:12] for r in p["used"]})
        p["fingerprints"] = sorted({r["fingerprint"]["text"] for r in p["used"]})
    return points


def ordered(points):
    return sorted(points.values(), key=lambda p: (p["variant"], value_key(p["value"])))


def spread_of(stat, name):
    """The spread statistic (a fraction) of a metric's statistics; None for one run or a zero median."""
    if stat is None or stat["n"] < 2 or stat["median"] == 0:
        return None
    if name == "range_over_median":
        return (stat["max"] - stat["min"]) / stat["median"]
    if name == "iqr_over_median":
        return (stat["q3"] - stat["q1"]) / stat["median"]
    raise ValueError(name)


def compare(points, klass, reference, bound, statistic):
    """One row per value and variant (other than the reference) that has numbers where the reference has: the ratio of the
    medians of the primary metric, the spread of each side, and whether the ratio is within the noise bound of 1. `bound` is a
    percent, or a function (variant, reference, value) -> (percent, what it is) for a bound that depends on the point."""
    primary = PRIMARY[klass]
    by = {(p["variant"], json.dumps(p["value"], sort_keys=True)): p for p in points.values()}
    rows = []
    for p in ordered(points):
        if p["variant"] == reference or primary not in p["stats"]:
            continue
        ref = by.get((reference, json.dumps(p["value"], sort_keys=True)))
        if ref is None or primary not in ref["stats"] or ref["stats"][primary]["median"] == 0:
            continue
        ratio = p["stats"][primary]["median"] / ref["stats"][primary]["median"]
        percent, what = bound(p["variant"], reference, p["value"]) if callable(bound) else (bound, "")
        rows.append({"value": p["value"], "variant": p["variant"], "reference": reference, "ratio": ratio,
                     "within_noise": round(abs(ratio - 1) * 100, 6) <= percent, "bound": percent, "bound_what": what,
                     "spread": spread_of(p["stats"][primary], statistic), "reference_spread": spread_of(ref["stats"][primary], statistic),
                     "n": p["stats"][primary]["n"], "reference_n": ref["stats"][primary]["n"],
                     "orientation": p["orientation"] or ref["orientation"]})
    return rows


def reference_variant(points):
    """The variant the others are compared with: the first of unoptimized, original, tcp_framed that has numbers, else the first."""
    have = sorted({p["variant"] for p in points.values() if p["stats"]})
    for v in ("unoptimized", "original", "tcp_framed"):
        if v in have:
            return v
    return have[0] if have else None
