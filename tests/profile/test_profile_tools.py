#!/usr/bin/env python3
"""test_profile_tools.py [MDP_PEER]: tools/profile (flamegraph.py, profile.py) on canned input worked out by hand. Counts and file contents only:
no timing, no rate.

  * flamegraph.py: the same folded file renders to the same bytes; the stamp is the hash of the source; --check accepts it and fails on
    a changed source, a changed picture, a missing stamp and a missing source; a line that is not `stack count` is refused
  * profile.py: `perf script` text read into stacks (an inlined frame, a symbol with parentheses, an unresolved library frame), folded per
    thread, the leading frames by self and inclusive share and an unresolved leaf listed under its caller; per-thread CPU and
    context switches over a window; the roles of numbered processes; `--duration` replaced; pinned keys of a sweep replaced (an unpinned
    key is an error); a point of a sweep found by its value; every committed configuration names a sweep point that exists
  * a host on battery or in the low-power profile sets the job aside (exit 3, SET_ASIDE, nothing started)
  * with MDP_PEER: one real configuration end to end with short windows (the files it leaves, the command line in them, the stamp of
    every picture); when perf is not permitted the job says so and still leaves the rest
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "profile"))
import flamegraph  # noqa: E402
import profile as prof  # noqa: E402

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what)


def write(path, text):
    with open(path, "w") as f:
        f.write(text)


def test_flamegraph():
    d = tempfile.mkdtemp(prefix="profile_test_")
    folded = os.path.join(d, "t.folded")
    write(folded, "main;a;b 3\nmain;a;c 1\nmain;d 6\n")
    svg = flamegraph.write(folded, title="t")
    first = open(svg).read()
    flamegraph.write(folded, title="t")
    check(open(svg).read() == first, "the same source renders to the same bytes")
    digest = subprocess.run(["sha256sum", folded], capture_output=True, text=True).stdout.split()[0]
    check(first.startswith("<!-- mdp-flamegraph source=t.folded sha256=%s tool=flamegraph.py " % digest), "the first line is the stamp with the hash of the source")
    check("(10 samples)" in first, "the title carries the sample count")
    errors, n = flamegraph.check([d])
    check(n == 1 and not errors, "--check accepts a fresh picture: %r" % errors)
    check(flamegraph.main(["--check", d]) == 0, "--check exits 0 on a fresh picture")
    # the widths: main is the whole row, d is 6 of 10
    check('width="1400.0"' in first and 'width="840.0"' in first, "frame widths follow the counts (all 1400, d 840)")
    write(folded, "main;a;b 3\nmain;a;c 1\nmain;d 7\n")
    errors, _ = flamegraph.check([d])
    check(len(errors) == 1 and "stale" in errors[0], "a changed source makes the picture stale: %r" % errors)
    flamegraph.write(folded, title="t")
    write(svg, open(svg).read().replace("main;", "main:") + " ")
    errors, _ = flamegraph.check([d])
    check(len(errors) == 1 and "not what flamegraph.py renders" in errors[0], "a changed picture is found: %r" % errors)
    lines = open(svg).read().split("\n", 1)[1]
    write(svg, lines)
    errors, _ = flamegraph.check([d])
    check(len(errors) == 1 and "no stamp" in errors[0], "a picture without a stamp is found: %r" % errors)
    flamegraph.write(folded, title="t")
    os.unlink(folded)
    errors, _ = flamegraph.check([d])
    check(len(errors) == 1 and "missing" in errors[0], "a missing source is found: %r" % errors)
    write(folded, "no count here\n")
    try:
        flamegraph.read_folded(folded)
        check(False, "a line that is not `stack count` is refused")
    except ValueError:
        pass
    shutil.rmtree(d)


SCRIPT = """ 100 
\t    401000 put64 (inlined)
\t    401000 peer::payload::build(std::span<std::byte, 18446744073709551615ul>, bool) (/x/mdp_peer)
\t    402000 peer::(anonymous namespace)::runner::generate() (/x/mdp_peer)
\t    7f0001 [unknown] (/usr/lib/libc.so.6)

 100 
\t    7f0002 [unknown] (/usr/lib/libc.so.6)
\t    403000 mdp::sender::loop() (/x/mdp_peer)
\t    402000 peer::(anonymous namespace)::runner::generate() (/x/mdp_peer)

 101 
\t    404000 std::vector<int, std::allocator<int> >::push_back(int const&) (/x/mdp_peer)

 999 
\t    405000 other (/x/mdp_peer)
"""


def test_script():
    got = prof.parse_script(SCRIPT)
    check(len(got) == 4, "four samples: %d" % len(got))
    check(got[0] == (100, ["put64", "peer::payload::build", "peer::{anon}::runner::generate", "[libc.so.6]"]),
          "frames leaf first, an inlined frame kept, parameters dropped, an unresolved frame is named by its library: %r" % (got[0],))
    check(got[2][1] == ["std::vector<>::push_back"], "template arguments are dropped: %r" % (got[2][1],))
    owner = {100: ("req1", "peer-gen"), 101: ("req2", "peer-gen")}
    folded = prof.fold(got, owner)  # tid 999 has no owner: not counted
    check(set(folded) == {("req", "peer-gen")}, "processes of one role are one group: %r" % set(folded))
    stacks = folded[("req", "peer-gen")]
    check(sum(stacks.values()) == 3, "three samples of the group: %r" % sum(stacks.values()))
    t = prof.tops(stacks)
    self_ = dict(t["self"])
    check(t["samples"] == 3 and abs(self_["put64"] - 33.33) < 0.01 and abs(self_["[libc.so.6]"] - 33.33) < 0.01, "self shares by hand: %r" % (t["self"],))
    incl = dict(t["inclusive"])
    check(incl["peer::{anon}::runner::generate"] == 66.67, "inclusive share counts a frame once per stack: %r" % (t["inclusive"],))
    via = dict(t["unresolved_by_caller"])
    check("[libc.so.6]<-mdp::sender::loop" in via, "an unresolved leaf is listed under its caller: %r" % (via,))


def test_pieces():
    check(prof.group_name("req16") == "req" and prof.group_name("resp") == "resp", "the role of a numbered process")
    argv = ["x", "--duration", "10s", "--warmup", "2s"]
    check(prof.with_duration(argv, 12.5) == ["x", "--duration", "12.5s", "--warmup", "2s"], "--duration is replaced")
    check(prof.with_duration(["x"], 3) == ["x"], "a command line with no --duration is kept")
    check(prof.with_config(["x", "--config", "a=1;b=2"], "b=3") == ["x", "--config", "a=1;b=3"], "a key --config already has takes the new value (a key given twice is refused)")
    check(prof.with_config(["x", "--config", "a=1"], "b=3;c=4") == ["x", "--config", "a=1;b=3;c=4"], "new keys go to the end of --config")
    check(prof.with_config(["x"], "b=3") == ["x", "--config", "b=3"], "a command line with no --config gets one")
    check(prof.with_flags(["x", "--outstanding", "4096", "--size", "1"], [("--outstanding", "16"), ("--rate", "max")])
          == ["x", "--outstanding", "16", "--size", "1", "--rate", "max"], "a flag is replaced where present and added where not")
    check(prof.parse_strace("% time seconds usecs/call calls errors syscall\n 60,0 0,1 4 27 1 mmap\n 40,0 0,1 2 12 futex\n100,00 0,2 2 39 total\n")
          == {"mmap": 27, "futex": 12, "total": 39}, "the calls column of strace -c is read, with and without an errors column")
    check(prof.needs_reference([{"argv": ["a", "{rate_mps:150}"]}]) and not prof.needs_reference([{"argv": ["a", "--rate", "max"]}]), "a rate of the closed-loop maximum needs a calibration")
    check(prof.value_matches("4KiB", 4096) and prof.value_matches("1", 1.0) and prof.value_matches("overload", "overload") and not prof.value_matches("2", 1.0),
          "a point is found by the text of the sweep file or a number")
    before = {("req", 1): {"comm": "mdp-send", "user": 1.0, "system": 0.5, "vol": 100, "invol": 1}}
    after = {("req", 1): {"comm": "mdp-send", "user": 1.5, "system": 1.0, "vol": 300, "invol": 3},
             ("req", 2): {"comm": "new", "user": 9.0, "system": 9.0, "vol": 9, "invol": 9}}
    rows = prof.delta(before, after, 2.0)
    check(len(rows) == 1 and rows[0]["user"] == 0.25 and rows[0]["system"] == 0.25 and rows[0]["busy"] == 0.5, "busy share over a window by hand: %r" % rows)
    check(rows[0]["vol_per_s"] == 100.0 and rows[0]["invol_per_s"] == 1.0, "context switches per second by hand: %r" % rows)
    g = prof.group_rows([dict(rows[0], process="req1"), dict(rows[0], process="req2", busy=0.1, user=0.1, system=0.0)])
    check(len(g) == 1 and g[0]["threads"] == 2 and abs(g[0]["busy"] - 0.3) < 1e-9 and g[0]["busy_max"] == 0.5, "threads of a role grouped: mean and largest: %r" % g)
    # a sweep with a key pinned replaced
    d = tempfile.mkdtemp(prefix="profile_test_")
    src = os.path.join(d, "s.toml")
    write(src, '[vary]\nparameter = "size"\n\n[pinned]\nmax_message_size = "max"\nchecksum = "off"\n\n[run]\nmax_message_size = 1\n')
    out = prof.edited_sweep(src, {"max_message_size": '"2MiB"'}, {}, os.path.join(d, "out"))
    text = open(out).read()
    check('max_message_size = "2MiB"' in text and "max_message_size = 1" in text, "only the pinned key is replaced: %r" % text)
    try:
        prof.edited_sweep(src, {"nothing": "1"}, {}, os.path.join(d, "out2"))
        check(False, "a key the sweep does not pin is refused")
    except prof.JobError:
        pass
    shutil.rmtree(d)
    problems = prof.check_configs(prof.load_configs())
    check(not problems, "every committed configuration names a sweep point: %r" % problems)
    cfg = prof.load_configs()
    check(all(c.get("what") for c in cfg.values()), "every configuration says what it asks")


def test_aside(peer):
    d = tempfile.mkdtemp(prefix="profile_test_")
    real = prof.hostenv.power_state
    try:
        for state, why in (({"ac_online": False, "platform_profile": "balanced", "governor": {"powersave": 4}, "orientation_only": True, "reasons": []}, "on battery"),
                           ({"ac_online": True, "platform_profile": "low-power", "governor": {"powersave": 4}, "orientation_only": True, "reasons": []}, "low-power")):
            prof.hostenv.power_state = lambda cpus, s=state: s
            out = os.path.join(d, why.replace(" ", "_"))
            rc = prof.main(["run", "reqresp_open1", "--out", out, "--peer", peer or "/nonexistent"])
            check(rc == prof.STATUS_ASIDE, "%s: the job is set aside (exit %d)" % (why, rc))
            check(os.path.exists(os.path.join(out, "SET_ASIDE")) and why in open(os.path.join(out, "SET_ASIDE")).read(), "%s: SET_ASIDE names the reason" % why)
            check(not os.path.exists(os.path.join(out, "raw")), "%s: nothing was started" % why)
    finally:
        prof.hostenv.power_state = real
        shutil.rmtree(d)


def test_lane_and_limit():
    """A job in a lane narrower than its budget and the limit that ends a stuck run against the peers' drain timeout. Plans only: nothing is started."""
    import re
    drain = int(re.search(r"drain_timeout_ns = ([\d']+);", open(os.path.join(ROOT, "src", "peer", "options.h")).read()).group(1).replace("'", "")) / 1e9
    check(prof.GRACE_S >= drain + 15, "the job waits longer than the peers' drain timeout (%g s) after the load: %g s" % (drain, prof.GRACE_S))
    cpus = sorted(os.sched_getaffinity(0))
    if len(cpus) < 2:
        print("SKIPPED (the lane test): two CPUs are needed, this host has %d" % len(cpus))
        return
    lane = ",".join(str(c) for c in cpus[-2:])
    cmd = ["taskset", "-c", lane, sys.executable, os.path.join(ROOT, "tools", "profile", "profile.py"), "run", "oneway_cores4", "--dry-run"]   # a budget of 4 CPUs
    r = subprocess.run(cmd, capture_output=True, text=True)
    check(r.returncode == prof.STATUS_FAILED and "only 2 CPUs are available" in r.stderr, "two CPUs for a budget of 4 are refused without --parallel (exit %d): %s" % (r.returncode, r.stderr[-200:]))
    r = subprocess.run(cmd + ["--parallel", "2"], capture_output=True, text=True)
    check(r.returncode == prof.STATUS_FAILED and "--smoke" in r.stderr, "--parallel without --smoke is refused (exit %d): %s" % (r.returncode, r.stderr[-200:]))
    r = subprocess.run(cmd + ["--smoke", "--parallel", "2"], capture_output=True, text=True)
    check(r.returncode == 0 and "note: overcommitted: the CPU budget is 4 and the CPUs this run may use are 2" in r.stdout and ("CPUs " + lane) in r.stdout,
          "with --parallel the lane is used whole and the plan says so (exit %d): %s" % (r.returncode, (r.stdout + r.stderr)[-300:]))


def test_job(peer):
    sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
    from lib import execute  # noqa: E402
    if execute.sanitizer_build(peer):
        print("skipped: the job end to end is not run with a sanitizer build")
        return
    d = tempfile.mkdtemp(prefix="profile_test_")
    out = os.path.join(d, "job")
    pub = os.path.join(d, "published")
    rc = prof.main(["run", "reqresp_open1", "--out", out, "--peer", peer, "--smoke", "--no-allocs", "--ignore-power", "--publish", pub])
    check(rc == 0, "the smoke job exits 0 (got %d)" % rc)
    for f in ("command.txt", "profile.json", "summary.txt", "state.json", "raw/sweep.toml", "raw/req.json", "raw/resp.json"):
        check(os.path.exists(os.path.join(out, f)), "the job leaves %s" % f)
    if os.path.exists(os.path.join(out, "command.txt")):
        text = open(os.path.join(out, "command.txt")).read()
        check("tools/profile/profile.py run reqresp_open1" in text and "--listen" in text, "command.txt holds the command line and every process's command")
    p = json.load(open(os.path.join(out, "profile.json")))
    check(p["state_start"]["label"].startswith(("orientation only", "results")), "every profile carries its label: %r" % p["state_start"]["label"])
    check(len(p["threads_counters_window"]) > 0 and any(r["thread"].startswith("mdp-") for r in p["threads_counters_window"]), "the library's threads are listed")
    check("sendmmsg_calls" in p["summaries"]["req"], "the processes' own batch counters are read")
    if p["perf"]["ok"]:
        for f in sorted(os.listdir(os.path.join(out, "derived"))):
            if f.endswith(".svg"):
                break
        errors, n = flamegraph.check([os.path.join(out, "derived")])
        check(not errors, "every picture is stamped with its source: %r" % errors)
    else:
        check("not run" in open(os.path.join(out, "summary.txt")).read(), "perf not permitted: the summary says so")
    check(os.path.exists(os.path.join(pub, "summary.txt")) and not os.path.exists(os.path.join(pub, "perf.data")), "publish copies the small files only")
    shutil.rmtree(d)


def main():
    peer = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
    test_flamegraph()
    test_script()
    test_pieces()
    test_aside(peer)
    test_lane_and_limit()
    if peer:
        test_job(peer)
    if failures:
        print("%d check(s) failed" % len(failures))
        return 1
    print("profile tools: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
