#!/usr/bin/env python3
"""make_suite_fixture.py DIR [--seed-...]: a small suite data directory for the report phase's tests (tests/bench/test_suite_report.py).

Made-up numbers only (the records are the report fixtures' synthetic ones, tests/bench/make_report_fixtures.py). The directory is what `suite.py run` leaves, as
far as the report reads it: `suite.json` (items, the build and its reference, the label), `runs/` (take A), `noise/take-b` and `noise/take-c`, `drift/start` and
`drift/end`, `aside/`. Everything is orientation only (profile balanced, governor powersave).

What it holds, on purpose:

  msgsize_iops, cores_iops, msgsize_bulk, reqresp_cores   the four sweeps of the noise bound (takes A, B and C); small noise
  reqresp_outstanding_mtu9000   three variants over 1 to 256 open requests; the library crosses framed TCP between 64 and 256; a bimodal point (tcp_framed, 16: two
                                clusters of three repeats); a run whose integrity verdict failed (an ineligible run); a run flagged `dirty_tree` (left out, listed as
                                still flagged, with its twin set aside)
  msgsize_bulk                  two runs of one point taken at another commit (a point whose build differs)
  drift/start, drift/end        the same two points; the end is 20 % below the start at 64B
  the items that ran are `ran` in suite.json; every other item is `not selected`

Options for the seeded defects of a test: `--no-label` leaves `label` out of suite.json (a directory with no profile named).
"""
import json
import os
import random
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
import make_report_fixtures as mf  # noqa: E402
from lib import suite_manifest as sm  # noqa: E402

REFERENCE = "5ad1091fd181949ea313d01b187d5c60195a03c4"
LABEL = "orientation only, profile=balanced, governor=powersave"
OTHER_COMMIT = "fedcba9876543210fedcba9876543210fedcba98"
KEY = "unoptimized"


def curve(peak, half, v):
    return peak * v / (v + half)


MODEL = {"unoptimized": (160000.0, 60.0, 9000.0), "tcp_framed": (95000.0, 6.0, 3900.0), "udp_mmsg": (130000.0, 8.0, 3700.0)}
IOPS = {"unoptimized": 400000.0, "tcp_framed": 600000.0, "udp_mmsg": 900000.0}
SIZE_BYTES = {"64B": 64, "1KiB": 1024, "1MiB": 1 << 20}


def write(base, sweep, klass, variant, param, value, rep, rate, size, cpu, **kw):
    p50 = round(1e6 * 16 / rate, 3) if klass == "reqresp" else 0
    rid, b, rec = mf.run_record(sweep, klass, variant, param, value, rep, round(rate, 3), size, (p50, round(p50 * 1.6, 3), round(p50 * 2.1, 3)), cpu,
                                performance=False, **kw)
    mf.write_run(base, sweep, rid, b, rec)
    return rid


def noise_sweeps(base, rng, repeats, scale=1.0, spread=0.02, only=None, fixed=None):
    """The four sweeps of the noise bound under `base` (a runs directory): (sweep, class, parameter, variants, values, base rate)."""
    for sweep, klass, param, values in (("msgsize_iops", "iops", "size", ("64B", "1KiB")), ("cores_iops", "iops", "cores", (1, 4)),
                                        ("msgsize_bulk", "bulk", "size", ("1MiB",)), ("reqresp_cores", "reqresp", "cores", (1, 4))):
        if only and sweep not in only:
            continue
        for variant in ("unoptimized", "tcp_framed", "udp_mmsg"):
            for value in values:
                if only and only[sweep] and (variant, value) not in only[sweep]:
                    continue
                for rep in range(1, repeats + 1):
                    if klass == "iops":
                        rate = IOPS[variant] * (0.8 if value in ("1KiB",) else 1.0) * (1.0 if sweep == "msgsize_iops" else (0.5 if value == 1 else 1.0))
                        size = SIZE_BYTES.get(value, 256)
                    elif klass == "bulk":
                        rate = {"unoptimized": 750.0, "tcp_framed": 1800.0, "udp_mmsg": 660.0}[variant]
                        size = 1 << 20
                    else:
                        rate = MODEL[variant][0] * (0.3 if value == 1 else 0.9)
                        size = 4096
                    rate *= scale * (1.0 + rng.uniform(-spread, spread))
                    kw = {}
                    if fixed and (sweep, variant, value, rep) in fixed:
                        kw = fixed[(sweep, variant, value, rep)]
                    write(base, sweep, klass, variant, param, value, rep, rate, size, round(3000 * (1.0 + rng.uniform(-0.02, 0.02)), 3), **kw)


def build(out, label=True):
    rng = random.Random(7)
    if os.path.isdir(out):
        shutil.rmtree(out)
    runs, take_b, take_c = (os.path.join(out, "runs"), os.path.join(out, "noise", "take-b"), os.path.join(out, "noise", "take-c"))
    # take A: the four sweeps, five repeats; one point's two runs at another commit
    other = {("msgsize_bulk", KEY, "1MiB", r): {"commit": OTHER_COMMIT} for r in (4, 5)}
    noise_sweeps(runs, rng, 5, fixed=other)
    noise_sweeps(take_b, rng, 3)
    noise_sweeps(take_c, rng, 3)
    # drift guard: the end is 20 % below the start at 64B
    for sub, scale64 in (("start", 1.0), ("end", 0.8)):
        base = os.path.join(out, "drift", sub)
        for value in ("64B", "1KiB"):
            for rep in (1, 2, 3):
                rate = IOPS["tcp_framed"] * (0.8 if value == "1KiB" else 1.0) * (scale64 if value == "64B" else 1.0) * (1.0 + rng.uniform(-0.01, 0.01))
                write(base, "msgsize_iops", "iops", "tcp_framed", "size", value, rep, rate, SIZE_BYTES[value], 3000.0)
    # the request/response sweep
    sweep = "reqresp_outstanding_mtu9000"
    flagged = []
    for variant in ("unoptimized", "tcp_framed", "udp_mmsg"):
        peak, half, cpu = MODEL[variant]
        for value in (1, 16, 64, 256):
            reps = 6 if (variant, value) == ("tcp_framed", 16) else 5
            for rep in range(1, reps + 1):
                rate = curve(peak, half, value) * (1.0 + rng.uniform(-0.02, 0.02))
                kw = {}
                if (variant, value) == ("tcp_framed", 16):
                    rate = curve(peak, half, value) * (0.80 if rep <= 3 else 1.20) * (1.0 + rng.uniform(-0.01, 0.01))
                if (variant, value, rep) == ("unoptimized", 16, 3):
                    kw["failed"] = ["integrity"]
                if (variant, value, rep) == ("udp_mmsg", 64, 5):
                    kw["flags"] = [("dirty_tree", "clean_tree", "tracked files differ from commit " + mf.COMMIT[:12])]
                    kw["dirty"] = True
                rid = write(os.path.join(runs), sweep, "reqresp", variant, "outstanding", value, rep, rate, 4096, cpu, **kw)
                if kw.get("flags"):
                    flagged.append({"sweep": sweep, "run": rid, "flags": ["dirty_tree"]})
    # the set-aside twin of the flagged run (the suite moved it to aside/ and took the point again)
    os.makedirs(os.path.join(out, "aside", sweep), exist_ok=True)
    with open(os.path.join(out, "aside", sweep, "flagged-twin.txt"), "w") as f:
        f.write("a run set aside after it was flagged: the report reads nothing under aside/\n")
    write_suite_json(out, flagged, label)
    return out


def write_suite_json(out, flagged, label):
    m = sm.load()
    ran = {"drift-start", "msgsize_iops", "msgsize_bulk", "cores_iops", "reqresp_cores", "noise-take-b", "noise-take-c", "reqresp_outstanding_mtu9000", "drift-end"}
    items = {}
    for i in m.items:
        if i["id"] in ran:
            items[i["id"]] = {"outcome": "ran", "text": "", "attempts": 1, "runs": 0}
        else:
            items[i["id"]] = {"outcome": "not selected", "text": "", "attempts": 1, "runs": 0}
    items["reqresp_outstanding_mtu9000"]["flagged"] = flagged
    items["reqresp_outstanding_mtu9000"]["aside"] = [{"sweep": "reqresp_outstanding_mtu9000", "run": "udp_mmsg.outstanding=64.r5.twin", "flags": ["dirty_tree"],
                                                      "to": "aside/reqresp_outstanding_mtu9000/flagged-twin.txt"}]
    doc = {"schema": 1, "manifest_hash": m.hash if hasattr(m, "hash") else "0" * 64, "profile": "full", "variants": [], "label": LABEL, "build_label": "unoptimized",
           "build": {"commit": REFERENCE, "dirty": False, "address": "x", "label": "unoptimized", "compiler": "fixture-gcc 1.0", "buildtype": "release", "flags": ["-O3", "-DNDEBUG"], "reference": {"commit": REFERENCE, "library_tree_same": True}},
           "preflight": {"state": {"ac": True, "profile": "balanced", "governor": "powersave", "turbo": "on"}, "details": {}},
           "runner_args": [], "tools": {}, "include_skipped": [], "started": "fixture", "finished": "fixture", "items": items, "auto_items": None}
    if not label:
        del doc["label"]
    with open(os.path.join(out, "suite.json"), "w") as f:
        json.dump(doc, f, indent=1, sort_keys=True)
        f.write("\n")


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    if len(args) != 1:
        print(__doc__)
        return 2
    build(args[0], label="--no-label" not in argv)
    print("wrote the fixture suite under %s" % args[0])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
