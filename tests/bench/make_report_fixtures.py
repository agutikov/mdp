#!/usr/bin/env python3
"""make_report_fixtures.py [DIR]: the small set of raw run folders the report is held to (default tests/bench/fixtures/runs).

The records are synthetic: a seeded generator writes, for each run, `status.json` and a `run.json` with the sections and the
fields tools/bench/report.py reads (the `bench` section, the peers' summaries, the verdicts, the fingerprint), shaped as the
runner's records are but without the collectors and the series (the report does not read them). Every number is made up; the
fingerprint's label says so. The stand-in peer of the runner's tests writes no summary, so a run through it has no record to
report on; a real record is far larger than a fixture of a hundred runs may be.

The set holds, on purpose:

  reqresp_outstanding_mtu9000   a host in the performance profile: odd repeat counts, a run with a failed verdict (flag and record),
                                with a missing collector, a dirty tree, a noisy neighbour, a point with every run flagged, a refused
                                and a failed run
  cores_iops                    class iops, a parameter with a word among its values, the original (a bench section, no record)
  msgsize_bulk                  class bulk, every run orientation only (profile balanced)
  reqresp_loss, reqresp_rtt     the parameters that have their own plot

`make_report_fixtures.py --check` regenerates the set in memory and compares it with the files, byte for byte.
"""
import hashlib
import json
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
FIXTURES = os.path.join(HERE, "fixtures", "runs")
COMMIT = "0123456789abcdef0123456789abcdef01234567"
PERFORMANCE_LABEL = "synthetic fixture record: not a measurement"
ORIENTATION_LABEL = "orientation only: profile=balanced, ac=True, governor=powersave"
ORIENTATION_REASONS = ["platform profile is balanced, not performance", "governor is powersave on the run's CPUs, not performance"]
WINDOW_S = 10.0


def slug(v):
    return "".join(c if c.isalnum() or c in "_.=+-" else "_" for c in str(v))


def fingerprint(performance=True, dirty=False, commit=COMMIT):
    return {
        "fingerprint_version": 1,
        "kernel": {"release": "6.0.0-fixture", "version": "#1 fixture", "machine": "x86_64"},
        "cpu": {"available": True, "model": "Synthetic CPU", "logical_cpus": 8, "governor": {"performance" if performance else "powersave": 8}},
        "power": {"available": True, "ac_online": True, "platform_profile": "performance" if performance else "balanced"},
        "build": {"available": True, "directory": "<build>",
                  "options": {"buildtype": "release", "optimization": "3", "debug": False, "b_sanitize": []}},
        "git": {"available": True, "commit": commit, "dirty": dirty},
        "interfaces": {"lo": {"available": True, "mtu": 65536}},
        "label": PERFORMANCE_LABEL if performance else ORIENTATION_LABEL,
    }


def summary(role, rate, size, requests, rtt, cpu_ns_per_msg, pattern):
    """The fields of a peer's summary the report reads (and a few that name it)."""
    n = int(rate * WINDOW_S)
    cpu_s = cpu_ns_per_msg * n * 2 / 1e9
    s = {"schema": 3, "tool": "fixture", "pattern": pattern, "role": role, "msgs_per_s": rate, "payload_gbytes_per_s": rate * size / 1e9,
         "tx_messages": 0, "rx_messages": 0, "requests_sent": 0, "responses_sent": 0, "tx_payload_bytes": 0,
         "cpu_user_s": round(cpu_s * 0.6, 6), "cpu_system_s": round(cpu_s * 0.4, 6),
         "rtt_count": 0, "rtt_us_p50": 0, "rtt_us_p99": 0, "rtt_us_p999": 0}
    if pattern == "reqresp":
        if role == "both":
            s.update(tx_messages=n, rx_messages=n, requests_sent=n, tx_payload_bytes=n * size, rtt_count=n,
                     rtt_us_p50=rtt[0], rtt_us_p99=rtt[1], rtt_us_p999=rtt[2])
        else:
            s.update(rx_messages=n, responses_sent=n)
    else:
        if role == "sender":
            s.update(tx_messages=n, tx_payload_bytes=n * size)
        else:
            s.update(rx_messages=n)
    return s


def run_record(sweep, klass, variant, param, value, repeat, rate, size, rtt, cpu, flags=(), failed=(), performance=True, quick=False,
               dirty=False, pattern=None, commit=COMMIT):
    pattern = pattern or ("reqresp" if klass == "reqresp" else "uni")
    rid = "%s.%s=%s.r%d.%s" % (variant, param, slug(value), repeat, hashlib.sha256(
        json.dumps([sweep, variant, param, value, repeat, commit, quick, list(flags)], sort_keys=True).encode()).hexdigest()[:10])
    required = {"verdicts", "collectors", "governor", "environment"}
    flag_list = [{"flag": f, "category": c, "detail": d} for f, c, d in flags]
    if not performance:
        flag_list.append({"flag": "power_state", "category": "governor", "detail": "; ".join(ORIENTATION_REASONS)})
    if quick:
        flag_list.append({"flag": "quick_override", "category": "environment", "detail": "shortened by --quick: never a result"})
    bench = {
        "run_id": rid, "sweep": sweep, "class": klass, "variant": variant, "parameter": param, "value": value, "repeat": repeat, "seed": repeat,
        "labels": [], "duration_s": 10.0, "warmup_s": 2.0,
        "quick": {"duration_s": 3.0, "warmup_s": 1.0, "repeats": 3} if quick else None, "cpu_budget": 4, "cpus": "0,1,2,3", "placement": {},
        "orientation_only": not performance, "orientation_reasons": [] if performance else list(ORIENTATION_REASONS), "flags": flag_list,
        "eligible": not any(f["category"] in required for f in flag_list), "environment_checks": [], "load_average": [0.1, 0.1, 0.1],
        "drivers": [], "busy_share_of_cpus": 0.0}
    if variant == "original":
        return rid, bench, None
    peers = []
    if pattern == "reqresp":
        peers = [{"name": "resp", "summary": summary("receiver", rate, size, 0, rtt, cpu, pattern), "collectors": {"available": True},
                  "verdicts": {"failed": []}},
                 {"name": "req", "summary": summary("both", rate, size, 0, rtt, cpu, pattern), "collectors": {"available": True},
                  "verdicts": {"failed": []}}]
    else:
        peers = [{"name": "resp", "summary": summary("receiver", rate, size, 0, rtt, cpu, pattern), "collectors": {"available": True},
                  "verdicts": {"failed": []}},
                 {"name": "send", "summary": summary("sender", rate, size, 0, rtt, cpu, pattern), "collectors": {"available": True},
                  "verdicts": {"failed": []}}]
    verdict_names = ["integrity", "unique_delivery", "loss_accounting", "bounded_memory", "eventual_completion", "no_library_failure", "clock_sane"]
    verdicts = {"eligible": not failed, "failed": list(failed), "unavailable": [],
                "verdicts": {n: ("fail" if n in failed else "pass") for n in verdict_names}}
    record = {"run_schema": 2, "fingerprint": fingerprint(performance, dirty, commit), "peers": peers, "verdicts": verdicts,
              "series": "series.csv", "bench": bench}
    return rid, bench, record


def write_run(base, sweep, rid, bench, record, state="complete", reason=""):
    d = os.path.join(base, sweep, rid)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "status.json"), "w") as f:
        json.dump({"state": state, "reason": reason}, f, indent=1)
        f.write("\n")
    if record is None:
        with open(os.path.join(d, "bench.json"), "w") as f:
            json.dump(bench, f, indent=1, sort_keys=True)
            f.write("\n")
    else:
        with open(os.path.join(d, "run.json"), "w") as f:
            json.dump(record, f, indent=1, sort_keys=True)
            f.write("\n")
    return d


def noise(rng, spread):
    return 1.0 + rng.uniform(-spread, spread)


# the made-up behaviour of a variant: peak rate, and the outstanding count at which it reaches half of it; cost per message
MODEL = {"unoptimized": (60000.0, 30.0, 9000.0), "tcp_framed": (95000.0, 6.0, 3900.0), "udp_mmsg": (130000.0, 8.0, 3700.0)}


def build(base):
    rng = random.Random(20240601)

    def reqresp_point(sweep, variant, value, rep, rate_of, **kw):
        peak, half, cpu = MODEL[variant]
        rate = rate_of(peak, half, value) * noise(rng, 0.03)
        p50 = round(1e6 * (value if isinstance(value, (int, float)) and sweep.endswith("mtu9000") else 16) / rate, 3)
        rtt = (p50, round(p50 * 1.6, 3), round(p50 * 2.1, 3))
        rid, b, rec = run_record(sweep, "reqresp", variant, kw.pop("param"), value, rep, round(rate, 3), 4096, rtt, round(cpu * noise(rng, 0.03), 3), **kw)
        return rid, b, rec

    # ---- reqresp_outstanding_mtu9000: three variants, three values, five repeats
    sweep = "reqresp_outstanding_mtu9000"
    for variant in ("unoptimized", "tcp_framed", "udp_mmsg"):
        for value in (1, 16, 256):
            for rep in range(1, 6):
                kw = {"param": "outstanding"}
                if (variant, value, rep) == ("unoptimized", 1, 3):
                    kw["failed"] = ["integrity"]  # the record's verdict failed and no flag says so: the report reads the verdicts too
                if (variant, value, rep) == ("tcp_framed", 16, 4):
                    kw["flags"] = [("collector_missing", "collectors", "req: perf unavailable (perf_event_paranoid is 3)")]
                if (variant, value, rep) == ("unoptimized", 256, 5):
                    kw["flags"] = [("dirty_tree", "clean_tree", "tracked files differ from commit 0123456789ab")]
                    kw["dirty"] = True
                if (variant, value, rep) == ("udp_mmsg", 16, 2):
                    kw["flags"] = [("noisy_neighbour", "environment", "other work used 35% of the run's CPUs before the start (limit 20%)")]
                if (variant, value) == ("udp_mmsg", 256):
                    kw["flags"] = [("environment_changed", "environment", "tools/env/loopback.sh check: differs after the run")]
                rid, b, rec = reqresp_point(sweep, variant, value, rep, lambda peak, half, v: peak * v / (v + half), **kw)
                write_run(base, sweep, rid, b, rec)
    for variant, value, state, reason in (("unoptimized", 1, "refused", "needs owner environment: tools/env/netns.sh check differs"),
                                          ("tcp_framed", 256, "failed", "the run did not finish: requester exited with status 3")):
        rid, b, _ = run_record(sweep, "reqresp", variant, "outstanding", value, 6, 1.0, 4096, (1, 1, 1), 1.0)
        write_run(base, sweep, rid + "." + state, b, None, state, reason)

    # ---- cores_iops: class iops, a word among the values, the original
    sweep = "cores_iops"
    for variant, scale in (("unoptimized", 1.0), ("original", 1.0)):
        for value, factor in ((1, 1.0), (2, 1.8), (4, 3.1), ("unrestricted", 3.4)):
            for rep in range(1, 4):
                rate = 250000.0 * factor * (1.0 if variant == "unoptimized" else 1.3) * noise(rng, 0.04)
                rid, b, rec = run_record(sweep, "iops", variant, "cores", value, rep, round(rate, 3), 256, (0, 0, 0),
                                         round(2500 / factor, 3), flags=([("no_verdicts", "verdicts", "the original has no summary or verdicts: packets per second only"),
                                                                           ("collector_missing", "collectors", "no collectors are attached to the original")]
                                                                          if variant == "original" else []))
                write_run(base, sweep, rid, b, rec)

    # ---- msgsize_bulk: class bulk, every run orientation only
    sweep = "msgsize_bulk"
    for variant, gb in (("unoptimized", 1.1), ("tcp_framed", 2.4)):
        for value in (1 << 20, 4 << 20):
            for rep in range(1, 4):
                size = value
                rate = gb * 1e9 / size * noise(rng, 0.05) * (1.0 if value == 1 << 20 else 1.15)
                rid, b, rec = run_record(sweep, "bulk", variant, "size", value, rep, round(rate, 3), size, (0, 0, 0), round(120000 * noise(rng, 0.04), 3),
                                         performance=False)
                write_run(base, sweep, rid, b, rec)

    # ---- reqresp_loss and reqresp_rtt: the parameters with their own plots
    sweep = "reqresp_loss"
    for variant in ("unoptimized", "tcp_framed"):
        for value, keep in ((0.0, 1.0), (0.1, 0.97), (1.0, 0.72), (5.0, 0.31)):
            for rep in range(1, 4):
                peak = MODEL[variant][0] * 0.5
                rate = peak * keep * noise(rng, 0.04)
                p50 = round(1e6 * 16 / rate, 3)
                rid, b, rec = run_record(sweep, "reqresp", variant, "loss", value, rep, round(rate, 3), 4096, (p50, round(p50 * 2.5, 3), round(p50 * 6, 3)),
                                         round(MODEL[variant][2] * noise(rng, 0.03), 3))
                write_run(base, sweep, rid, b, rec)
    sweep = "reqresp_rtt"
    for variant in ("unoptimized", "tcp_framed"):
        for value in (None, 0.001, 0.01):
            for rep in range(1, 4):
                base_rtt = 60.0 + (0.0 if value is None else value * 1e6)
                rate = 16 / (base_rtt * 1e-6) * 0.9 * noise(rng, 0.03) * (1.0 if variant == "unoptimized" else 1.03)
                rid, b, rec = run_record(sweep, "reqresp", variant, "rtt", value, rep, round(rate, 3), 4096,
                                         (round(base_rtt, 3), round(base_rtt * 1.3, 3), round(base_rtt * 1.8, 3)), round(MODEL[variant][2] * noise(rng, 0.03), 3))
                write_run(base, sweep, rid, b, rec)


def tree_bytes(base):
    out = {}
    for dirpath, _dirs, files in os.walk(base):
        for f in files:
            p = os.path.join(dirpath, f)
            with open(p, "rb") as fh:
                out[os.path.relpath(p, base)] = fh.read()
    return out


def main(argv):
    import tempfile
    check = "--check" in argv
    args = [a for a in argv if not a.startswith("--")]
    out = args[0] if args else FIXTURES
    with tempfile.TemporaryDirectory() as tmp:
        build(tmp)
        made = tree_bytes(tmp)
    if check:
        have = tree_bytes(out) if os.path.isdir(out) else {}
        bad = [("missing " if k not in have else "differs ") + k for k in sorted(made) if have.get(k) != made[k]]
        bad += ["extra " + k for k in sorted(set(have) - set(made))]
        for b in bad:
            print("make_report_fixtures: " + b, file=sys.stderr)
        print("fixtures: %s (%d files)" % ("differ" if bad else "ok", len(made)))
        return 1 if bad else 0
    import shutil
    if os.path.isdir(out):
        shutil.rmtree(out)
    for k, v in made.items():
        p = os.path.join(out, k)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(v)
    print("wrote %d files under %s" % (len(made), out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
