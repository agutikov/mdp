#!/usr/bin/env python3
"""test_sweep.py [MDP_PEER TCP_FRAMED UDP_MMSG]

The sweep files of tools/bench/sweeps and the tools that read them (sweep.py, plan.py, coverage.py), held without running a
benchmark. Nothing here reads a clock or the speed of the machine.

  * units: sizes, durations and percentages are parsed with their unit and a bad one is rejected;
  * every committed file parses, is of one class, carries a status, varies exactly one parameter (all its points differ in
    that parameter and nothing else) and pins the rest;
  * every rule of the format has a case that breaks it (committed files changed in memory): unknown keys in every table, a
    missing key, two parameters varied, a pinned parameter that is also varied, a value of the wrong kind, repeats, warm-up,
    class limits, status against what the file needs, a variant that cannot be built or does not honour a parameter, an
    environment that does not fit, sizes against the block size, the answer-size and transfer rules;
  * every committed file expands to run plans: the count is points x variants x repeats, the order is repeat-major, the
    CPU budget is the same for every variant of a point, the original has positional arguments only and its labels, the read
    and write forms carry the answer size on the responder only, the first files are the primary workload;
  * the flags the plans give a program are flags that program has (read from the built binaries), and the environment commands
    of every network plan are accepted by the scripts of tools/env in their --dry-run mode;
  * the matrix: every entry of every row is covered by a file or is out with its reason, an entry that is out is covered by
    nothing, and the committed coverage table is what the generator writes.
"""
import contextlib
import copy
import io
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import coverage  # noqa: E402
import plan  # noqa: E402
import sweep as sw  # noqa: E402

failures = []
checks = [0]


def check(cond, what):
    checks[0] += 1
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


def dump_toml(d):
    """The few shapes a sweep file has: scalars and lists at the top, tables of scalars and lists."""
    def val(v):
        if isinstance(v, bool):
            return "true" if v else "false"
        if isinstance(v, (int, float)):
            return repr(v)
        if isinstance(v, str):
            return json.dumps(v)
        if isinstance(v, list):
            return "[" + ", ".join(val(x) for x in v) + "]"
        raise TypeError(v)
    out = [k + " = " + val(v) for k, v in d.items() if not isinstance(v, dict)]
    for k, v in d.items():
        if isinstance(v, dict):
            out += ["", "[%s]" % k] + [kk + " = " + val(vv) for kk, vv in v.items()]
    return "\n".join(out) + "\n"


def committed(name):
    with open(os.path.join(sw.SWEEPS, name + ".toml"), "rb") as f:
        return tomllib.load(f)


def rejects(name, change, what, expect, root=sw.ROOT, stem=None):
    """Loads the committed file `name`, changes it in memory, and demands that validation fails with `expect` in a message."""
    raw = copy.deepcopy(committed(name))
    change(raw)
    try:
        sw.validate(raw, "case", root, stem=stem or name)
    except sw.SweepError as e:
        check(any(expect in line for line in e.errors), "%s: expected %r in %s" % (what, expect, e.errors))
        return
    check(False, "%s: the file was accepted" % what)


def accepts(name, change, what):
    raw = copy.deepcopy(committed(name))
    change(raw)
    try:
        return sw.validate(raw, "case", sw.ROOT, stem=raw.get("name"))
    except sw.SweepError as e:
        check(False, "%s: rejected: %s" % (what, e.errors))


def units():
    check(sw.parse_bytes("4KiB") == 4096 and sw.parse_bytes(4096) == 4096 and sw.parse_bytes("4096") == 4096, "size 4KiB")
    check(sw.parse_bytes("1MiB") == 1 << 20 and sw.parse_bytes("64MiB") == 64 << 20 and sw.parse_bytes("2 GiB") == 2 << 30, "sizes")
    check(sw.parse_bytes("4k") == 4096 and sw.parse_bytes("4K") == 4096, "size K")
    for bad in ("4XiB", "1.5KiB", "-1", "", "KiB", True, 1.5, None):
        try:
            sw.parse_bytes(bad)
            check(False, "size %r accepted" % (bad,))
        except ValueError:
            check(True, "size rejected")
    check(sw.parse_seconds("10s") == 10 and sw.parse_seconds("500ms") == 0.5 and sw.parse_seconds(2) == 2 and sw.parse_seconds("2m") == 120,
          "durations")
    check(abs(sw.parse_seconds("0.1ms") - 1e-4) < 1e-15, "0.1ms")
    for bad in ("10x", "ms", "-1", True):
        try:
            sw.parse_seconds(bad)
            check(False, "duration %r accepted" % (bad,))
        except ValueError:
            check(True, "duration rejected")
    check(sw.parse_percent("0.1%") == 0.1 and sw.parse_percent(5) == 5 and sw.parse_percent("90") == 90, "percentages")
    for bad in ("x%", "-1", True, "1.2.3"):
        try:
            sw.parse_percent(bad)
            check(False, "percentage %r accepted" % (bad,))
        except ValueError:
            check(True, "percentage rejected")
    check(sw.parse_burst("1%:8") == (1.0, 8) and sw.parse_burst("none") is None, "burst loss")
    check(sw.PARAMS["rtt"][0]("native") is None and abs(sw.PARAMS["rtt"][0]("0.5ms") - 5e-4) < 1e-15, "rtt")
    check(sw.max_message_size_for(1024) == 8_192_000 and sw.max_message_size_for(4096) == 133_431_296, "size model of the library")
    with open(os.path.join(ROOT, "include", "mdp", "config.h")) as f:
        check("return 8 * (block - 24);" in f.read(), "the size model is the one in include/mdp/config.h")


def committed_files():
    files = sw.sweep_files()
    check(len(files) >= 30, "sweep files are committed (%d)" % len(files))
    sweeps, errors = sw.load_all()
    check(not errors, "every committed file parses: %s" % errors)
    names = [s.name for s in sweeps]
    check(len(set(names)) == len(names), "names are unique")
    check({s.klass for s in sweeps} == set(sw.CLASSES), "every class has a file")
    check({s.status for s in sweeps} >= {"ready", "needs_owner_hardware"}, "ready and needs_owner_hardware files exist")
    check(all(s.name == os.path.splitext(os.path.basename(s.path))[0] for s in sweeps), "name is the file name")
    for s in sweeps:
        pts = s.points()
        check(len(pts) == len(s.vary_values) >= 2, "%s: at least two points" % s.name)
        # exactly one parameter varies: any two points differ in the varied parameter and (after the block size follows an
        # MTU) in nothing else
        derived = {"block_size", "max_message_size"} if s.pinned.get("block_size") == "from_mtu" else set()
        for a in pts[1:]:
            diff = {k for k in a if a[k] != pts[0][k]} - derived
            check(diff == {s.vary_param}, "%s: points differ in %s, not only in %s" % (s.name, diff, s.vary_param))
        check(s.vary_param not in s.pinned, "%s: the varied parameter is not pinned" % s.name)
        check(s.status != "ready" or s.env["kind"] == "loopback", "%s: ready means loopback" % s.name)
        check(s.status != "ready" or not s.needs_root(), "%s: ready needs nothing of the owner" % s.name)
        check(s.status == "ready" or s.reason, "%s: a file that is not ready says why" % s.name)
        check(s.repeats >= 3 and s.spread and s.spread[1] > 0, "%s: repeats and spread" % s.name)
        check(all(sw.variant_problem(v) is None for v in s.variants), "%s: variants can be built" % s.name)
        check("optimized" not in s.variants, "%s: no variant that does not exist yet" % s.name)
    # the primary workload comes first: its files exist and are what the decision asks
    by = {s.name: s for s in sweeps}
    o = by["reqresp_outstanding_mtu9000"]
    check(o.vary_values == [1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096], "outstanding 1..4096")
    check(o.pinned["size"] == 4096 and o.pinned["pattern"] == "reqresp" and o.pinned["block_size"] == 4096 and o.pinned["mtu"] == 9000,
          "mtu 9000 form: 4 KiB request, 4 KiB blocks")
    f = by["reqresp_outstanding_mtu1500"]
    check(f.pinned["block_size"] == 1024 and f.pinned["mtu"] == 1500, "mtu 1500 form: 1 KiB blocks")
    check("loopback-only" in o.labels and "loopback-only" in f.labels, "the forms are labelled loopback-only on the loopback")
    check(by["reqresp_loss"].vary_values == [0, 0.1, 1, 5] and by["reqresp_loss"].env["loss_via"] == "library", "loss 0, 0.1, 1, 5 % by the filter")
    check(by["reqresp_loss_netns"].status == "needs_owner_hardware", "netem rows need the owner's environment")
    check(by["reqresp_incast"].pinned["topology"] == "N:1", "incast is N:1")
    check(by["reqresp_mixed_transfer_64mib"].vary_values == [0, 64 << 20] and by["reqresp_mixed_transfer_256mib"].vary_values == [0, 256 << 20],
          "the transfers of 64 and 256 MiB")
    check(by["reqresp_recovery_burst"].vary_param == "burst_drop", "recovery after a burst")
    check(by["reqresp_size_boundary"].vary_values == [4096, 4160], "4096 against 4096 + 64")
    check(by["reqresp_read_outstanding"].pinned["answer_size"] == 4096 and by["reqresp_read_outstanding"].pinned["size"] == 64, "read form")
    check(by["reqresp_write_outstanding"].pinned["answer_size"] == 64 and by["reqresp_write_outstanding"].pinned["size"] == 4096, "write form")
    check(by["cores_iops"].variants[0] == "original" and by["cores_iops"].vary_param == "cores", "the original takes part in the cores sweep")
    # quoted units and plain numbers are the same value
    a = accepts("reqresp_size_boundary", lambda r: r["vary"].update(values=["4KiB", 4160]), "units in vary")
    check(a is not None and a.vary_values == [4096, 4160], "4KiB == 4096 in a vary list")


def rejections():
    base = "reqresp_outstanding_mtu9000"
    r = lambda change, what, expect, name=base: rejects(name, change, what, expect)
    # unknown keys, in every table
    r(lambda d: d.update(colour="red"), "unknown top-level key", "colour: unknown key")
    for table in ("vary", "run", "environment", "spread"):
        r(lambda d, t=table: d[t].update(bogus=1), "unknown key in [%s]" % table, "[%s] bogus: unknown key" % table)
    r(lambda d: d["pinned"].update(bogus=1), "unknown pinned parameter", "[pinned] bogus: not a parameter")
    r(lambda d: d.update(collectors={"list": ["process", "kernel", "derived"], "extra": 1}), "unknown key in [collectors]", "[collectors] extra")
    r(lambda d: d.update(eligibility={"require": ["verdicts"], "extra": 1}), "unknown key in [eligibility]", "[eligibility] extra")
    # required keys
    for key in ("name", "description", "class", "status", "variants", "vary", "pinned", "run", "environment", "spread"):
        r(lambda d, k=key: d.pop(k), "missing %s" % key, key)
    for key in ("pattern", "size", "cores", "buildtype", "block_size", "max_message_size", "checksum"):
        r(lambda d, k=key: d["pinned"].pop(k), "missing pinned %s" % key, "[pinned] %s: required" % key)
    r(lambda d: d["pinned"].pop("outstanding", None) or d["vary"].update(parameter="loss", values=[0, 1]), "reqresp pins the outstanding requests",
      "[pinned] outstanding: required")
    r(lambda d: d["run"].pop("repeats"), "missing repeats", "[run] repeats: required")
    # names and enums
    r(lambda d: d.update(name="other_name"), "name is the file name", "must be the file name", )
    r(lambda d: d.update(**{"class": "mixed"}), "class", "class: 'mixed' is not one of")
    r(lambda d: d.update(status="done"), "status", "status: 'done' is not one of")
    r(lambda d: d["environment"].update(kind="cloud"), "environment", "kind: 'cloud' is not one of")
    r(lambda d: d.update(variants=["unoptimized", "sctp"]), "unknown variant", "unknown variant 'sctp'")
    r(lambda d: d.update(variants=["unoptimized", "unoptimized"]), "variant twice", "listed twice")
    r(lambda d: d.update(variants=[]), "no variant", "variants: required")
    r(lambda d: d.update(variants=["unoptimized", "optimized"]), "optimized cannot be built yet", "'optimized' cannot be built")
    # one varied parameter
    r(lambda d: d["vary"].update(parameter=["outstanding", "size"]), "two parameters", "exactly one parameter")
    r(lambda d: d["vary"].update(parameter="colour"), "unknown parameter", "is not a parameter")
    r(lambda d: d["vary"].update(values=[8]), "one value", "at least two values")
    r(lambda d: d["vary"].update(values=[8, 8]), "same value twice", "listed twice")
    r(lambda d: d["vary"].update(values=[8, "x"]), "value of the wrong kind", "outstanding:")
    r(lambda d: d["vary"].update(values=[0, 8]), "value out of range", "outside 1..")
    r(lambda d: d["pinned"].update(outstanding=64), "pinned and varied", "[pinned] outstanding: this is the varied parameter")
    r(lambda d: d.update(vary={"size": ["4KiB", "8KiB"]}), "vary written as a table of parameters", "[vary] size: unknown key")
    # units in pinned
    r(lambda d: d["pinned"].update(size="4XiB"), "bad size unit", "[pinned] size:")
    r(lambda d: d["pinned"].update(mtu=9000.5), "mtu not whole", "[pinned] mtu:")
    r(lambda d: d["run"].update(duration="ten"), "bad duration", "[run] duration:")
    r(lambda d: d["run"].update(warmup="10s"), "warm-up not shorter", "warmup: 10s is not shorter")
    r(lambda d: d["run"].update(repeats=2), "too few repeats", "at least 3")
    r(lambda d: d["spread"].update(limit="0%"), "spread limit", "[spread] limit")
    r(lambda d: d["spread"].update(statistic="stddev"), "spread statistic", "[spread] statistic")
    r(lambda d: d.update(collectors={"list": ["process"]}), "collectors that are always taken", "always taken")
    r(lambda d: d.update(collectors={"list": ["process", "kernel", "derived", "strace"]}), "unknown collector", "[collectors] list")
    r(lambda d: d.update(eligibility={"require": ["governor"]}), "verdicts always required", "always required")
    # class rules
    r(lambda d: d["pinned"].update(pattern="uni"), "reqresp class needs reqresp", "class reqresp needs pattern reqresp")
    r(lambda d: d.update(**{"class": "iops"}), "iops class with 4 KiB", "class iops is 64 B to 1 KiB")
    r(lambda d: d.update(**{"class": "bulk"}), "bulk class with 4 KiB", "class bulk is 1 MiB and up")
    r(lambda d: d["pinned"].update(pattern="reqresp") or d.update(**{"class": "iops"}), "iops is one-way", "is one-way", name="msgsize_iops")
    r(lambda d: d["pinned"].update(pattern="reqresp"), "one-way class with reqresp", "is one-way", name="msgsize_iops")
    r(lambda d: (d["vary"].update(parameter="pattern", values=["reqresp", "uni"]), d["pinned"].pop("pattern"), d["pinned"].update(outstanding=8)), "pattern cannot vary in reqresp",
      "pattern cannot vary in class reqresp")
    # status
    r(lambda d: d.update(status="ready"), "ready on a network environment", "status: ready, but", name="reqresp_loss_netns")
    r(lambda d: d.update(status="ready"), "ready that needs sysctl", "status: ready, but", name="reqresp_sockbuf")
    r(lambda d: d.update(status="needs_owner_hardware", reason="x", needs=["O-" + "001"]), "hardware that is not needed",
      "nothing in it needs more than the loopback")
    r(lambda d: d.pop("reason"), "no reason", "reason: required", name="reqresp_loss_netns")
    r(lambda d: d.pop("needs"), "no needs", "needs: required", name="reqresp_loss_netns")
    r(lambda d: d.update(needs=["ledger"]), "needs not an id", "needs: expected a list", name="reqresp_loss_netns")
    # variants against parameters
    r(lambda d: d["pinned"].update(size="4KiB"), "original has 1 KiB only", "original has only size = 1024", name="cores_iops")
    r(lambda d: d["pinned"].update(sockbuf="1MiB"), "original has no socket buffer knob", "original does not honour sockbuf", name="cores_iops")
    r(lambda d: d["pinned"].update(topology="N:1", peers=2), "original is one pair", "original does not honour", name="cores_iops")
    r(lambda d: d["pinned"].update(pattern="reqresp"), "iperf does not do reqresp", "iperf_tcp does not do the pattern", name="msgsize_iops")
    r(lambda d: d.update(**{"class": "reqresp"}) or d["pinned"].update(pattern="reqresp", outstanding=8), "iperf in reqresp", "does not do the pattern",
      name="msgsize_iops")
    r(lambda d: d["vary"].update(values=["1MiB", "4MiB"]) or d.update(**{"class": "bulk"}), "iperf udp sends at most one datagram", "sends at most 65507",
      name="msgsize_iops")
    r(lambda d: d["pinned"].update(answer_size="4KiB"), "tcp has no answer size", "tcp_framed does not honour answer_size",
      name="reqresp_size_boundary")
    r(lambda d: d["pinned"].update(transfer="64MiB"), "tcp has no transfer", "tcp_framed does not honour transfer", name="reqresp_size_boundary")
    r(lambda d: d["pinned"].update(tcp_buffer="4KiB"), "tcp buffer is for tcp_framed", "does not honour tcp_buffer", name="msgsize_iops")
    r(lambda d: d.update(variants=["unoptimized", "tcp_framed"]), "tcp takes no loss on the loopback", "tcp_framed cannot take loss", name="reqresp_loss")
    r(lambda d: d.update(variants=["unoptimized", "udp_mmsg"]), "raw udp takes loss by the shim, not the filter", "cannot take loss through the library",
      name="reqresp_loss")
    r(lambda d: d.update(variants=["unoptimized", "iperf_udp"]), "iperf takes no loss", "cannot take loss", name="loss_wide_shim")
    r(lambda d: d.update(variants=["unoptimized", "tcp_framed"]), "tcp takes no duplication on the loopback", "cannot take duplication",
      name="reqresp_duplication")
    r(lambda d: d.update(variants=["unoptimized", "tcp_framed"]), "tcp has no peer restart", "does not honour peer_restart", name="reqresp_peer_restart")
    # sizes against the block size and the MTU
    r(lambda d: d["vary"].update(values=[0, "256MiB"]), "256 MiB needs 8 KiB blocks", "above the largest message", name="reqresp_mixed_transfer_64mib")
    r(lambda d: d["pinned"].update(max_message_size="1GiB"), "max_message_size above the block's", "is above the", )
    r(lambda d: d["pinned"].update(mtu=1500), "4 KiB block does not fit MTU 1500", "does not fit MTU 1500")
    r(lambda d: d["pinned"].update(size="1KiB", answer_size="9MiB", block_size="1KiB", mtu=1500), "answer above the largest message", "answer_size:")
    r(lambda d: d["pinned"].update(answer_size="10B"), "answer below the header", "[pinned] answer_size:")
    r(lambda d: d["pinned"].update(size="10B"), "size below the test header", "[pinned] size:")
    r(lambda d: d["pinned"].update(pattern="uni") or d.update(**{"class": "iops"}) or d["pinned"].update(size="1KiB", answer_size="64B"),
      "answers only in reqresp", "only the pattern reqresp has answers")
    r(lambda d: d["pinned"].update(block_size="from_mtu"), "from_mtu needs the MTU varied", "from_mtu follows the MTU")
    # topology
    r(lambda d: d["pinned"].update(peers=4), "1:1 has one peer", "topology 1:1 has one peer")
    r(lambda d: d["pinned"].update(topology="1:1"), "varying peers needs an N", "the number of peers is varied", name="reqresp_incast")
    # environment
    r(lambda d: d["pinned"].update(rtt="10ms"), "rtt on the loopback", "the loopback has no round trip time")
    r(lambda d: d["pinned"].update(offload="off"), "offloads on the loopback", "offloads of the loopback")
    r(lambda d: d["pinned"].update(heterogeneous="rtt_mix", peers=2, topology="N:1"), "heterogeneous on the loopback", "need netem")
    r(lambda d: (d["vary"].update(parameter="mtu", values=[1500, 9000]), d["pinned"].pop("mtu"), d["pinned"].update(outstanding=8)), "the loopback's MTU cannot vary",
      "the loopback's MTU cannot be varied")
    r(lambda d: d.update(labels=[]), "network form on the loopback without the label", "must carry the label loopback-only")
    r(lambda d: d["pinned"].update(loss=1), "loss on the loopback needs a route", "loss_via", name="reqresp_size_boundary")
    r(lambda d: d["environment"].update(loss_via="library"), "loss_via on netns", "only the loopback has a filter", name="reqresp_loss_netns")
    r(lambda d: d["environment"].update(loss_via="tc"), "loss_via unknown", "loss_via: 'tc' is not")
    r(lambda d: d["pinned"].pop("mtu"), "netns needs the MTU", "[pinned] mtu: required in a network environment", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(mtu=65536), "a veth cannot do 65536", "above what a veth can carry", name="reqresp_loss_netns")
    r(lambda d: d["environment"].update(kind="physical"), "physical needs a description", "description: required for physical", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(mtu=1400, block_size="1KiB"), "physical link MTU", "a physical link is at 1500 or 9000", name="reqresp_outstanding_physical")
    r(lambda d: d["pinned"].update(reorder=5), "reorder in netem needs a delay", "reorder: netem reorders only", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(burst_loss="1%:4"), "two loss models", "two loss models", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(burst_drop=4), "one burst dropped by the library only", "a loopback condition", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(hold="2s"), "a held request needs the shim on the loopback", "a loopback condition", name="reqresp_loss_netns")
    r(lambda d: d["pinned"].update(hold="2s"), "a held request needs loss_via = shim", "a loopback condition", name="reqresp_burst_loss")
    r(lambda d: d["pinned"].update(pattern="uni", size="1KiB", block_size="1KiB"), "a held request is a request/response row", "pattern reqresp", name="reqresp_hold_message")
    r(lambda d: d["pinned"].update(loss=1) or d["environment"].update(loss_via="shim"), "the shim forwards one pair", "the shim forwards one pair",
      name="reqresp_incast")
    # a variant whose script is missing cannot be built
    with tempfile.TemporaryDirectory() as empty:
        rejects("reqresp_size_boundary", lambda d: None, "no script, no build", "cannot be built: tools/bench_build.sh does not exist", root=empty)
    # a file that is not TOML, or not there
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "broken.toml")
        with open(p, "w") as f:
            f.write("name = \n")
        try:
            sw.load(p)
            check(False, "broken TOML accepted")
        except sw.SweepError as e:
            check("not valid TOML" in e.errors[0], "broken TOML: %s" % e.errors)
        try:
            sw.load(os.path.join(d, "absent.toml"))
            check(False, "absent file accepted")
        except sw.SweepError as e:
            check("cannot be read" in e.errors[0], "absent file")
        # every error of a file is reported, not only the first
        with open(os.path.join(d, "two.toml"), "w") as f:
            f.write(dump_toml({"name": "two", "colour": 1, "description": "x"}))
        try:
            sw.load(os.path.join(d, "two.toml"))
        except sw.SweepError as e:
            check(len(e.errors) >= 4, "all the errors are listed (%d)" % len(e.errors))
    # the command line of the validator
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "sweep.py"), os.path.join(sw.SWEEPS, "reqresp_loss.toml")],
                       capture_output=True, text=True)
    check(p.returncode == 0 and "valid" in p.stdout, "sweep.py on a valid file")
    with tempfile.TemporaryDirectory() as d:
        raw = copy.deepcopy(committed("reqresp_loss"))
        raw["bogus"] = 1
        raw["name"] = "bad_one"
        path = os.path.join(d, "bad_one.toml")
        with open(path, "w") as f:
            f.write(dump_toml(raw))
        p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "sweep.py"), path], capture_output=True, text=True)
        check(p.returncode == 1 and "bogus: unknown key" in p.stderr, "sweep.py fails on an invalid file and says where: %r" % p.stderr)


def plans(binaries):
    sweeps, _ = sw.load_all()
    all_runs = {}
    for s in sweeps:
        runs = plan.expand(s)
        all_runs[s.name] = runs
        check(len(runs) == len(s.vary_values) * len(s.variants) * s.repeats, "%s: runs = points x variants x repeats" % s.name)
        ids = [r["id"] for r in runs]
        check(len(set(ids)) == len(ids), "%s: run ids are unique" % s.name)
        check([r["repeat"] for r in runs] == sorted(r["repeat"] for r in runs), "%s: repeat-major order" % s.name)
        per_point = {}
        for r in runs:
            per_point.setdefault((r["repeat"], json.dumps(r["vary"], sort_keys=True)), set()).add(json.dumps(r["cpu_budget"]))
            check(r["processes"] and all(pr["argv"] for pr in r["processes"]), "%s: processes have command lines" % r["id"])
            check(r["class"] == s.klass and r["status"] == s.status, "%s: class and status are the file's" % r["id"])
            check(r["warmup_s"] < r["duration_s"] and r["spread"]["limit_percent"] > 0, "%s: warm-up and spread" % r["id"])
        check(all(len(v) == 1 for v in per_point.values()), "%s: one CPU budget for every variant of a point" % s.name)
        check(all(r["seed"] == r["repeat"] for r in runs), "%s: the seed is the repeat" % s.name)
        # the plan is deterministic
        check(json.dumps(plan.expand(s), sort_keys=True) == json.dumps(runs, sort_keys=True), "%s: expansion is deterministic" % s.name)
    runs = all_runs["cores_iops"]
    orig = [r for r in runs if r["variant"] == "original"][0]
    check(orig["labels"][:3] == ["unreliable data", "packets per second only", "not verified"], "the original is labelled unreliable, packets/s only")
    check(all(a and not a.startswith("--") for pr in orig["processes"] for a in pr["argv"][1:]), "the original takes positional arguments only")
    check(orig["build"] == ["tools/build_original.sh"], "the original is built from its tag by tools/build_original.sh")
    check(all("--" not in " ".join(pr["argv"]) for pr in orig["processes"]), "no flags for the original")
    ip = [r for r in all_runs["msgsize_iops"] if r["variant"] == "iperf_tcp"][0]
    check("not eligible for goodput claims" in ip["labels"] and "wire rate" in ip["labels"], "iperf is labelled wire rate, not eligible")
    read = all_runs["reqresp_read_outstanding"][0]
    resp = [pr for pr in read["processes"] if pr["name"] == "resp"][0]["argv"]
    req = [pr for pr in read["processes"] if pr["name"] == "req"][0]["argv"]
    check(resp[resp.index("--answer-size") + 1] == "4096" and "--answer-size" not in req, "read form: the responder answers 4 KiB, the requester asks 64 B")
    check(req[req.index("--size") + 1] == "64", "read form: small request")
    # one request held back: the shim is on the path at every value (0 s holds nothing: the reference), the other points hold for their time
    for r in all_runs["reqresp_hold_message"]:
        shim = [pr for pr in r["processes"] if pr["name"] == "shim"]
        check(len(shim) == 1, "%s: the shim is on the path" % r["id"])
        argv = shim[0]["argv"]
        check(argv[argv.index("--hold-after") + 1] == "3" and argv[argv.index("--hold-for") + 1] == "%g" % r["vary"]["hold"],
              "%s: the shim holds one request for the point's time, from 1 s after the warm-up: %s" % (r["id"], argv))
        check(argv[argv.index("--drop-fwd") + 1] == "0" and argv[argv.index("--drop-rev") + 1] == "0", "%s: the shim drops nothing else" % r["id"])
    # a burst falls after the warm-up
    check(plan.BURST_AT > 30000 * 2, "the burst of burst_drop starts after the 2 s warm-up at 30 thousand requests per second")
    write = all_runs["reqresp_write_outstanding"][0]
    resp = [pr for pr in write["processes"] if pr["name"] == "resp"][0]["argv"]
    req = [pr for pr in write["processes"] if pr["name"] == "req"][0]["argv"]
    check(resp[resp.index("--answer-size") + 1] == "64" and req[req.index("--size") + 1] == "4096", "write form: 4 KiB request, small answer")
    first = all_runs["reqresp_outstanding_mtu9000"][0]
    check(first["id"] == "reqresp_outstanding_mtu9000/unoptimized/outstanding=1/r1", "run id: %s" % first["id"])
    check("--block-size" in first["processes"][0]["argv"] and "4KiB" in first["processes"][0]["argv"], "block size reaches the peer")
    incast = [r for r in all_runs["reqresp_incast"] if r["vary"] == {"peers": 8} and r["variant"] == "unoptimized"][0]
    check([pr["name"] for pr in incast["processes"]].count("resp") == 1 and sum(1 for pr in incast["processes"] if pr["name"].startswith("req")) == 8,
          "incast: eight requesters, one responder")
    resp = [pr for pr in incast["processes"] if pr["name"] == "resp"][0]["argv"]
    check(resp[resp.index("--expect-sources") + 1] == "8", "incast: the responder expects eight sources")
    mixed = [r for r in all_runs["reqresp_mixed_transfer_64mib"] if r["vary"] == {"transfer": 64 << 20}][0]
    resp = [pr for pr in mixed["processes"] if pr["name"] == "resp"][0]["argv"]
    xfer = [pr for pr in mixed["processes"] if pr["name"] == "xfer"][0]["argv"]
    check(resp[resp.index("--expect-sources") + 1] == "2" and xfer[xfer.index("--size") + 1] == str(64 << 20), "mixed: a second source carries the transfer")
    loss = [r for r in all_runs["reqresp_loss"] if r["vary"] == {"loss": 5.0}][0]
    check(all("--drop-rate" in pr["argv"] and pr["argv"][pr["argv"].index("--drop-rate") + 1] == "0.05" for pr in loss["processes"]),
          "loss 5 % is a drop probability of 0.05 on each peer")
    burst = all_runs["reqresp_burst_loss"][-1]
    check(any("drop@1x64/6400" in pr["argv"] for pr in burst["processes"]) or any("--script" in pr["argv"] for pr in burst["processes"]), "burst loss is a script")
    shim = [r for r in all_runs["loss_wide_shim"] if r["variant"] == "udp_mmsg" and r["vary"] == {"loss": 1}][0]
    check(any(pr["name"] == "shim" for pr in shim["processes"]), "loss through the shim starts the shim")
    netem = [r for r in all_runs["reqresp_loss_netns"] if r["variant"] == "tcp_framed" and r["vary"] == {"loss": 1}][0]
    check(["tools/env/netem.sh", "--loss", "1", "up"] in netem["environment"]["setup"] and all(pr.get("namespace") for pr in netem["processes"]),
          "netem loss and the namespaces of the peers")
    check(any(d["kind"] == "restart" for r in all_runs["reqresp_peer_restart"] for d in r["drivers"]), "peer restart is a driver")
    check(any(d["kind"] == "calibrate" for r in all_runs["reqresp_offered_load"] for d in r["drivers"]), "offered load calibrates")
    check(all(r["environment"]["kind"] == "physical" and r["environment"]["notes"] for r in all_runs["reqresp_outstanding_physical"]), "physical: owner's hosts")

    # flags: what the plans pass a program is a flag the program has
    if binaries:
        helps = {}
        for key, exe in binaries.items():
            helps[key] = subprocess.run([exe, "--help"], capture_output=True, text=True).stdout
        import baseline  # noqa: E402
        iperf_flags = set(baseline.parser()._option_string_actions)
        bad = set()
        for runs in all_runs.values():
            for r in runs:
                for pr in r["processes"]:
                    exe = pr["argv"][0]
                    flags = [a for a in pr["argv"][1:] if a.startswith("--")]
                    key = {"{mdp_peer}": "mdp_peer", "{tcp_framed}": "tcp_framed", "{udp_mmsg}": "udp_mmsg"}.get(exe)
                    if key:
                        bad |= {(key, f) for f in flags if f not in helps[key]}
                    elif exe == "tools/bench/iperf.py":
                        bad |= {("iperf.py", f) for f in flags if f not in iperf_flags}
        check(not bad, "flags the plans pass that the programs do not have: %s" % sorted(bad))
    else:
        print("SKIPPED: no built mdp_peer, tcp_framed, udp_mmsg: the flags of the plans were NOT checked against the programs")

    # the loss shim is read by its own parser (what it reads is plain numbers: `--duration 34s` once stopped every run of a
    # shim sweep at the start)
    import udp_shim  # noqa: E402
    shims = 0
    for runs in all_runs.values():
        for r in runs:
            for pr in r["processes"]:
                if pr["argv"][0] == "tools/udp_shim.py":
                    shims += 1
                    argv = [re.sub(r"\{(listen|addr):[a-z]+\}", "127.0.0.1:1", a) for a in pr["argv"][1:]]
                    try:
                        with contextlib.redirect_stderr(io.StringIO()):
                            udp_shim.parser().parse_args(argv)
                    except SystemExit:
                        check(False, "%s: the shim cannot read %s" % (r["id"], argv))
    check(shims > 0, "the plans start the shim (%d runs)" % shims)

    # every environment command of a network plan is accepted by its script in --dry-run mode (nothing is changed)
    seen = set()
    for runs in all_runs.values():
        for r in runs:
            for key in ("setup", "teardown"):
                for cmd in r["environment"][key]:
                    seen.add(tuple(cmd))
    check(len(seen) >= 8, "environment commands are planned (%d distinct)" % len(seen))
    for cmd in sorted(seen):
        script = os.path.join(ROOT, cmd[0])
        check(os.path.exists(script), "%s exists" % cmd[0])
        p = subprocess.run([script, "--dry-run"] + list(cmd[1:]), capture_output=True, text=True, timeout=60)
        check(p.returncode == 0 and p.stdout.strip() != "", "%s --dry-run is accepted: rc %d %s" % (shlex.join(cmd), p.returncode, p.stderr.strip()[-200:]))


def plan_cli():
    exe = [sys.executable, os.path.join(ROOT, "tools", "bench", "plan.py")]
    p = subprocess.run(exe + [os.path.join(sw.SWEEPS, "reqresp_loss.toml"), "--dry-run"], capture_output=True, text=True)
    check(p.returncode == 0 and p.stdout.count("reqresp_loss/unoptimized/loss=") == 4 * 5 and "--drop-rate 0.05" in p.stdout, "plan.py --dry-run lists every run")
    p = subprocess.run(exe + ["--all", "--summary"], capture_output=True, text=True)
    check(p.returncode == 0 and len(p.stdout.splitlines()) == len(sw.sweep_files()), "plan.py --all --summary: one line per file")
    p = subprocess.run(exe + ["--all", "--check"], capture_output=True, text=True)
    check(p.returncode == 0 and "expand to" in p.stdout, "plan.py --all --check")
    p = subprocess.run(exe + ["--json", os.path.join(sw.SWEEPS, "pattern_oneway.toml")], capture_output=True, text=True)
    runs = json.loads(p.stdout)
    check(p.returncode == 0 and len(runs) == 10 and {r["vary"]["pattern"] for r in runs} == {"uni", "bi"}, "plan.py --json")
    p = subprocess.run(exe + [os.path.join(sw.SWEEPS, "matrix.toml"), "--check"], capture_output=True, text=True)
    check(p.returncode == 1 and p.stderr.strip() != "", "plan.py refuses a file that is not a sweep: %r" % p.stderr[:80])
    p = subprocess.run(exe, capture_output=True, text=True)
    check(p.returncode == 2, "plan.py without a mode is a usage error")


def matrix():
    rows, errors = coverage.load_matrix()
    check(not errors, "the matrix file is well formed: %s" % errors)
    sweeps, serrors = sw.load_all()
    check(not serrors, "sweeps load")
    check(len(rows) >= 15, "the matrix has the table's rows and the scenarios (%d)" % len(rows))
    problems = coverage.problems(rows, sweeps)
    check(not problems, "every entry of the matrix is covered or out with a reason: %s" % problems)
    outs = 0
    for row, res in coverage.compute(rows, sweeps):
        for e, status, files in res:
            check(status in ("ready", "needs_owner_hardware", "out"), "%s / %s: %s" % (row["ideas_parameter"], e["label"], status))
            if status == "out":
                outs += 1
                check(len(e["out"]) > 20, "%s / %s: the reason is a sentence" % (row["ideas_parameter"], e["label"]))
                # an out entry is covered by nothing
                e2 = {k: v for k, v in e.items() if k != "out"}
                check(not any(k in e2 for k in coverage.ENTRY_KINDS), "an out entry names nothing else")
    check(outs >= 1, "the matrix has an entry that is out (the MTU 576)")
    # a sweep file removed from the set leaves an entry uncovered: the check is not vacuous
    rest = [s for s in sweeps if s.name != "reqresp_duplication"]
    check(any("duplication" in p for p in coverage.problems(rows, rest)), "dropping the duplication file uncovers an entry")
    rest = [s for s in sweeps if s.env["kind"] != "physical"]
    check(any("physical" in p for p in coverage.problems(rows, rest)), "dropping the physical file uncovers an entry")
    # status of an entry follows its files: the 1500 MTU form needs the owner's environment
    table = {(r["ideas_parameter"], e["label"]): (st, f) for r, res in coverage.compute(rows, sweeps) for e, st, f in res}
    check(table[("Network MTU", "1500")][0] == "needs_owner_hardware", "MTU 1500 needs the owner's namespaces")
    check(table[("Packet loss", "0.1%")][0] == "ready", "loss 0.1 % runs through the filter")
    check(table[("Network MTU", "576")][0] == "out", "MTU 576 is out")
    check(table[("Protocol", "raw UDP")][0] == "ready" and table[("Traffic pattern", "request-response")][0] == "ready", "protocol and pattern rows")
    # the summary: one line per row of the ideas' table, counts that add up, the owner's needs named from the files
    text = "\n".join(coverage.summary(rows, sweeps))
    for row, res in coverage.compute(rows, sweeps):
        line = [l for l in text.splitlines() if l.startswith("| %s | " % row["ideas_parameter"])]
        check(len(line) == 1, "%s: one summary line" % row["ideas_parameter"])
        cells = [c.strip() for c in line[0].strip("|").split("|")]
        check(int(cells[1]) == len(res) and sum(int(c) for c in cells[2:5]) == len(res), "%s: ready + needs + out = entries: %s" % (row["ideas_parameter"], cells))
    check(text.index("`reqresp_burst_loss`") < text.index("### Each row"), "the primary workload's files come first")
    check("`reqresp_outstanding_physical` | needs two hosts" in text and "`reqresp_rtt`" in text.split("### What the owner provides")[1], "what the owner provides names the files that need it")
    p = subprocess.run([sys.executable, os.path.join(sw.HERE, "coverage.py"), "--summary"], capture_output=True, text=True)
    check(p.returncode == 0 and p.stdout.strip() == text.strip(), "coverage.py --summary prints the summary")
    # the committed table is what the generator writes
    with open(coverage.COVERAGE, encoding="utf-8") as f:
        check(f.read() == coverage.render(rows, sweeps), "sweeps/COVERAGE.md is what coverage.py writes")
    # the matrix file refuses what it does not know
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "m.toml")
        with open(path, "w") as f:
            f.write('[[row]]\nideas_parameter = "X"\nideas_values = "a, b"\nsplit = true\nbogus = 1\nentries = [{ label = "a", out = "x" }]\n')
        _, errs = coverage.load_matrix(path)
        check(any("bogus: unknown key" in e for e in errs) and any("not the items" in e for e in errs), "matrix: unknown key and labels not the ideas' items: %s" % errs)
        with open(path, "w") as f:
            f.write('[[row]]\nideas_parameter = "X"\nideas_values = "a"\nsplit = true\nentries = [{ label = "a", out = "x", vary_parameter = "size" }]\n')
        _, errs = coverage.load_matrix(path)
        check(any("exactly one of" in e for e in errs), "matrix: an entry is one kind of thing: %s" % errs)
    # the comparison with the ideas' text is by exact string
    errs = coverage.check_ideas(rows, {r["ideas_parameter"]: r["ideas_values"] for r in rows})
    check(not errs, "the matrix equals itself")
    changed = {r["ideas_parameter"]: r["ideas_values"] for r in rows}
    changed["Peer count"] = "1, 2, 4"
    check(any("Peer count" in e for e in coverage.check_ideas(rows, changed)), "a changed ideas row is found")
    del changed["Topology"]
    check(any("Topology" in e for e in coverage.check_ideas(rows, changed)), "a row of the matrix that the ideas do not have is found")
    extra = {r["ideas_parameter"]: r["ideas_values"] for r in rows}
    extra["New row"] = "x"
    check(any("New row" in e for e in coverage.check_ideas(rows, extra)), "a row of the ideas that the matrix lacks is found")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    binaries = {}
    if len(args) == 3:
        binaries = dict(zip(("mdp_peer", "tcp_framed", "udp_mmsg"), args))
    else:
        guess = {"mdp_peer": "build/src/peer/mdp_peer", "tcp_framed": "build/tools/bench/tcp_framed", "udp_mmsg": "build/tools/bench/udp_mmsg"}
        if all(os.path.exists(os.path.join(ROOT, g)) for g in guess.values()):
            binaries = {k: os.path.join(ROOT, g) for k, g in guess.items()}
    units()
    committed_files()
    rejections()
    plans(binaries)
    plan_cli()
    matrix()
    if failures:
        print("%d of %d checks failed" % (len(failures), checks[0]))
        return 1
    print("sweep tests: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
