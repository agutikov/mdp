#!/usr/bin/env python3
"""validate.py CHECK... : known-answer checks that the benchmark harness measures what it claims.

  calibrate   a responder of known cost (tcp_framed --work-ns): the runner and the collectors recover the configured cost
              per request, and the CPU they report equals what /proc says, read independently
  loss        the library's packet filter and tools/udp_shim.py configured at 1, 5 and 20 % read back as configured within a
              binomial bound, through the runner; the shim's drops are replayed exactly from its seed; the report's
              throughput-kept figure is recomputed from the raw runs
  placement   the CPUs a run's processes are allowed and run on, read from /proc, are the sweep's CPU budget; runs that
              cannot be placed are refused with the reason
  warmup      removing the warm-up changes the number only when the system is not in steady state (a responder with a ramp)
  repro       two full invocations of a short loopback sweep agree within the sweep's stated spread: an iops sweep (the
              baselines) and a loss row; the noise floor of the repeats
  noise       the repeats of one noisy point (iops, one-way 1 KiB, the library) against the frequency of the CPUs they ran on
  netem       the root-only netem read-back (tools/bench/validate/netem_readback.py), dry run: the commands only
  all         every check above

These runs read the clock (a rate, a CPU time per request): they are run by name, never in the gate (the gate holds the
structure and the deterministic parts: tests/bench/test_validate.py). Every number is labelled ORIENTATION ONLY unless the host
is on mains power in the `performance` platform profile with the `performance` governor, as the runner reads it (read, never changed). Raw runs go to --runs-dir (default runs/validate,
git-ignored); the text of each check goes to standard output and, with --out DIR, to DIR/CHECK.txt. Exit status 0 when every
check passed, 1 when one failed, 2 on usage.
"""
import argparse
import json
import os
import random
import shlex
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import vlib as c  # noqa: E402

ROOT = c.ROOT
SWEEP = {n: os.path.join(c.SWEEPS, "validate_%s.toml" % n) for n in ("known_cost", "loss_library", "loss_shim", "warmup_long", "warmup_none")}

# What each check is judged by, written down before the runs (the report quotes them).
COST_BOUND = 0.10           # the recovered cost per request is within 10 % of the cost configured (the sweeps' own spread limit)
TICKS = 1                   # a CPU time read from /proc is in clock ticks (10 ms): one tick of difference between two readings
LOSS_Z = 5.0                # standard deviations of the binomial a read-back loss may be away from the configured one
WARMUP_BOUND = 0.10         # two rates agree when they are within the sweep's spread limit
WORKS_NS = (0, 100_000, 400_000)


class Result:
    def __init__(self, name):
        self.name, self.lines, self.failed = name, [], 0

    def say(self, text=""):
        self.lines.append(text)

    def check(self, cond, text):
        if not cond:
            self.failed += 1
        self.lines.append("%s: %s" % ("PASS" if cond else "FAIL", text))
        return cond

    @property
    def ok(self):
        return self.failed == 0

    def text(self):
        return "\n".join(self.lines) + "\n"


def header(r, command):
    orientation, label = c.power()
    r.say("== %s" % r.name)
    r.say("$ " + command)
    r.say(label)
    r.say("")
    return orientation


def invoke(r, sweep, runs_dir, only=(), bench_dir=None, args=(), tag="", codes=(0,)):
    a = list(args)
    for o in only:
        a += ["--only", o]
    inv = c.Invocation(sweep, runs_dir, a, bench_dir=bench_dir, tag=tag)
    t = time.monotonic()
    inv.go()
    sweep = os.path.relpath(inv.sweep, ROOT) if os.path.isabs(inv.sweep) else inv.sweep
    cmd = "tools/bench/run.py %s --runs-dir %s %s" % (sweep, os.path.relpath(runs_dir, ROOT), " ".join(shlex.quote(os.path.relpath(x, ROOT) if os.path.isabs(x) else x) for x in inv.args))
    r.say("$ %s    # exit %s, %.0f s" % (cmd, inv.code, time.monotonic() - t))
    if inv.code not in codes:
        r.check(False, "the invocation ended with exit %s: %s" % (inv.code, inv.output[-600:].strip()))
    return inv


def used(runs):
    return [x for x in runs if x["kind"] == "used"]


def complete(runs):
    return [x for x in runs if x["state"] == "complete" and x["bench"]]


def why_not(runs):
    """Why runs are not in the report's numbers (a neighbour on the CPUs, a failed verdict, a run that did not finish)."""
    return "; ".join(sorted({"%s: %s" % (x["folder"][:30], "; ".join(x["reasons"])[:110]) for x in runs if x["kind"] != "used"}))


def rel(runs_dir):
    return os.path.relpath(runs_dir, ROOT)


# ------------------------------------------------------------------------------------------------------------- calibrate

def calibrate(a):
    r = Result("calibrate")
    header(r, "tools/bench/validate/validate.py calibrate")
    r.say("Known answer: the responder of tools/bench/tcp_framed spends W ns of the thread's CPU clock on every request before it")
    r.say("answers (--work-ns). It counts what its own clock says it spent (work_spent_ns / work_requests = S, a little above W:")
    r.say("one clock read). The harness must recover S: from CPU per request (all processes, the report's metric) and from the rate.")
    r.say("Stated bound: within %d %% of S (the sweep's own spread limit); the CPU of a process read from /proc by the collectors,"
          % round(COST_BOUND * 100))
    r.say("(utime + stime, whole clock ticks of %g ms), by the observer of this script, differ by at most %d tick per process; the peer's own"
          % (1000 / c.TICK, TICKS))
    r.say("getrusage against the scheduler's run time in ns (summed over the threads, read by the observer) and ticks against that time by at")
    r.say("most 2 ticks (utime and stime are each cut to a whole tick; the peer reads its CPU before it writes its output files); the report's")
    r.say("CPU per request against the observer's by at most 0.5 %.")
    r.say("")
    base = os.path.join(a.runs_dir, "calibrate")
    data = {}
    procs = []   # (work, run, name, collectors, peer, watch ticks, sched ns, messages)
    for w in WORKS_NS:
        d = c.stub_dir(os.path.join(base, "stub-%d" % w), w)
        runs_dir = os.path.join(base, "w%d" % w)
        inv = invoke(r, SWEEP["known_cost"], runs_dir, bench_dir=d)
        watch = inv.watcher.by_run()
        runs = c.runs_of(runs_dir, "validate_known_cost")
        r.check(len(used(runs)) == 6, "W=%d ns: 6 runs (2 points x 3 repeats) counted, %d did" % (w, len(used(runs))))
        for run in used(runs):
            rec = c.record_of(runs_dir, "validate_known_cost", run["folder"])
            value = run["bench"]["value"]
            resp = c.summary_of(rec, "resp")
            cfg = c.config_of(resp["summary"])
            spent = int(cfg["work_spent_ns"]) / int(cfg["work_requests"]) if cfg.get("work_requests") not in (None, "0") else 0.0
            data.setdefault((w, value), []).append({"cpu": run["metrics"]["cpu_ns_per_unit"], "rate": run["metrics"]["messages_per_s"], "spent": spent,
                                                    "spent_total": int(cfg.get("work_spent_ns", 0))})
            for p in rec["peers"]:
                wr = watch.get((run["folder"], p["name"]))
                procs.append({"work": w, "run": run["folder"], "name": p["name"], "collectors": p["collectors"]["process"]["cpu_s"],
                              "peer": p["summary"]["cpu_user_s"] + p["summary"]["cpu_system_s"], "watch": wr["ticks"] / c.TICK if wr else None,
                              "sched": wr["sched_ns"] / 1e9 if wr else None, "msgs": p["collectors"]["derived"]["messages"],
                              "requests": p["summary"]["requests_sent"], "spent": int(cfg.get("work_spent_ns", 0)) if p["name"] == "resp" else 0})
    r.say("")
    r.say("Per point (medians of 3 repeats):")
    rows = []
    for (w, v), xs in sorted(data.items()):
        cpu, rate, spent = (c.median([x[k] for x in xs]) for k in ("cpu", "rate", "spent"))
        rows.append([w, v, "%.0f" % spent, "%.0f" % cpu, "%.1f%%" % (100 * c.spread_of([x["cpu"] for x in xs])),
                     "%.0f" % rate, "%.1f%%" % (100 * c.spread_of([x["rate"] for x in xs])), "%.0f" % (1e9 / rate)])
    r.lines += c.table(rows, ["W ns", "outst.", "S ns/req", "cpu ns/req", "spread", "req/s", "spread", "1/rate ns"])
    r.say("")
    r.say("Recovered cost (S = what the stub's clock says it spent per request):")
    rows, ok = [], True
    for v in (8, 64):
        med = {w: {k: c.median([x[k] for x in data[(w, v)]]) for k in ("cpu", "rate", "spent")} for w in WORKS_NS}
        for (w0, w1, by) in ((0, 100_000, "cpu"), (100_000, 400_000, "cpu"), (0, 400_000, "cpu"), (100_000, 400_000, "rate")):
            known = med[w1]["spent"] - med[w0]["spent"]
            got = c.recovered_cost(med[w0], med[w1], by)
            err = c.relative_error(got, known)
            rows.append([v, "%d -> %d" % (w0, w1), "CPU per request" if by == "cpu" else "1 / rate", "%.0f" % known, "%.0f" % got, "%+.1f%%" % (100 * err),
                         "within" if abs(err) <= COST_BOUND else "OUTSIDE"])
            ok &= abs(err) <= COST_BOUND
    r.lines += c.table(rows, ["outst.", "W ns", "measured by", "known ns", "recovered ns", "error", "bound %d%%" % round(COST_BOUND * 100)])
    r.say("(The rate is read between the two non-zero costs only: with W = 0 the responder is not the bottleneck, and 1/rate is then the")
    r.say("cost of whichever process is.)")
    r.check(ok, "the cost per request is recovered within %d %% of the configured one, by CPU and by rate, at both queue depths" % round(COST_BOUND * 100))
    r.say("")
    r.say("CPU of every process: the collectors' last /proc sample, the peer's own getrusage, and an observer of this script reading /proc")
    r.say("by itself (utime + stime in ticks; the scheduler's run time summed over the threads in ns):")
    worst_c = worst_p = worst_s = 0.0
    missing = 0
    rows = []
    for p in procs:
        if p["watch"] is None:
            missing += 1
            continue
        dc, dp, ds = abs(p["collectors"] - p["watch"]), abs(p["peer"] - p["sched"]), abs(p["sched"] - p["watch"])
        worst_c, worst_p, worst_s = max(worst_c, dc), max(worst_p, dp), max(worst_s, ds)
        rows.append([p["work"], p["run"][:34], p["name"], "%.3f" % p["collectors"], "%.3f" % p["peer"], "%.2f" % p["watch"], "%.4f" % p["sched"],
                     "%.0f" % (1e9 * p["collectors"] / p["msgs"]), "%.0f" % (1e9 * p["watch"] / p["msgs"])])
    r.lines += c.table(rows[:8], ["W ns", "run", "proc", "collectors s", "peer s", "/proc s", "sched s", "coll ns/msg", "/proc ns/msg"])
    r.say("... (%d processes in all; the rest in the runs' folders)" % len(rows))
    tick = 1.0 / c.TICK
    r.check(missing == 0, "the observer saw every process (%d not seen)" % missing)
    r.check(worst_c <= TICKS * tick + 1e-9, "collectors' CPU equals /proc read independently: the largest difference %.3f s (bound %.3f s); per message identical" % (worst_c, TICKS * tick))
    r.check(worst_p <= 2 * tick + 1e-9, "the peer's own CPU (getrusage, read before it writes its output files) equals the scheduler's run time read later: the largest difference %.4f s (bound %.3f s)" % (worst_p, 2 * tick))
    r.check(worst_s <= 2 * tick + 1e-9, "utime + stime of /proc is within two ticks of the scheduler's run time: the largest difference %.3f s (bound %.3f s)" % (worst_s, 2 * tick))
    spent_ok = all(p["sched"] is None or p["spent"] / 1e9 <= p["sched"] + tick for p in procs if p["name"] == "resp")
    r.check(spent_ok, "the work the stub says it spent never exceeds the CPU the scheduler gave the responder (work_spent_ns <= run time)")
    # CPU per request of the report against the observer's
    worst = 0.0
    by_run = {}
    for p in procs:
        by_run.setdefault((p["work"], p["run"]), []).append(p)
    for (w, run), ps in by_run.items():
        if any(p["watch"] is None for p in ps):
            continue
        reqs = [p["requests"] for p in ps if p["name"] == "req"][0]
        report = sum(p["peer"] for p in ps) * 1e9 / reqs
        indep = sum(p["sched"] for p in ps) * 1e9 / reqs
        worst = max(worst, abs(report - indep) / indep)
    r.check(worst <= 0.005, "the report's CPU per request equals the observer's (the scheduler's run time of every process over requests sent): the largest difference %.2f %% (bound 0.5 %%)" % (100 * worst))
    return r


# -------------------------------------------------------------------------------------------------------------------- loss

def filter_counters(summary):
    cn = summary["stats"]["counters"]
    return cn["filter_tx_dropped"], cn["tx_decided_packets"], cn["filter_rx_dropped"]


def kept_by_hand(runs):
    """{value: percent} of the lowest-loss point's median, recomputed from the raw runs (not by the report's code)."""
    by = {}
    for run in runs:
        if run["kind"] == "used":
            by.setdefault(float(run["bench"]["value"]), []).append(run["metrics"]["messages_per_s"])
    med = {v: sorted(xs)[len(xs) // 2] if len(xs) % 2 else (sorted(xs)[len(xs) // 2 - 1] + sorted(xs)[len(xs) // 2]) / 2 for v, xs in by.items()}
    low = med[min(med)]
    return {v: 100 * m / low for v, m in sorted(med.items())}


def loss(a):
    r = Result("loss")
    header(r, "tools/bench/validate/validate.py loss")
    r.say("Bound: the dropped fraction of N packets is within %g standard deviations of the configured p, |k/N - p| <= %g sqrt(p(1-p)/N);"
          % (LOSS_Z, LOSS_Z))
    r.say("a filter that is exactly p fails one such check with probability about 6e-7 (the exact binomial tail at the smallest N is printed).")
    r.say("")
    base = os.path.join(a.runs_dir, "loss")
    # -- the library's filter
    lib_dir = os.path.join(base, "library")
    inv = invoke(r, SWEEP["loss_library"], lib_dir)
    runs = c.runs_of(lib_dir, "validate_loss_library")
    r.check(len(used(runs)) == 12, "library filter: 12 runs (4 loss values x 3 repeats) counted, %d did" % len(used(runs)))
    rows, smallest = [], None
    pooled = {}
    allok = True
    for run in sorted(used(runs), key=lambda x: (float(x["bench"]["value"]), x["bench"]["repeat"])):
        p_pct = float(run["bench"]["value"])
        rec = c.record_of(lib_dir, "validate_loss_library", run["folder"])
        for peer in rec["peers"]:
            k, n, rx = filter_counters(peer["summary"])
            if p_pct == 0:
                allok &= (k == 0 and rx == 0)
                continue
            ok, frac, lo, hi = c.within_binomial(k, n, p_pct / 100, LOSS_Z)
            allok &= ok and rx == 0
            smallest = (n, p_pct / 100) if smallest is None or n < smallest[0] else smallest
            pooled.setdefault(p_pct, [0, 0])
            pooled[p_pct][0] += k
            pooled[p_pct][1] += n
            rows.append(["%g%%" % p_pct, run["bench"]["repeat"], peer["name"], n, k, "%.3f%%" % (100 * frac), "%.3f%% .. %.3f%%" % (100 * lo, 100 * hi),
                         "within" if ok else "OUTSIDE"])
    r.say("Library filter (--drop-rate on each peer; counters of the summary: filter_tx_dropped over tx_decided_packets):")
    r.lines += c.table(rows, ["loss", "repeat", "peer", "N decided", "dropped", "read back", "bound", ""])
    r.check(allok, "every peer of every run read back its configured loss within %g sd, with no filter drop at loss 0 and none on receive" % LOSS_Z)
    if smallest:
        r.say("exact tail at the smallest N (%d, p=%g): P(|X - Np| > %g sd) = %.2e" % (smallest[0], smallest[1], LOSS_Z, c.binomial_tail(smallest[0], smallest[1], LOSS_Z)))
    for pct, (k, n) in sorted(pooled.items()):
        ok, frac, lo, hi = c.within_binomial(k, n, pct / 100, LOSS_Z)
        r.say("pooled at %g%%: %d of %d = %.4f%% (bound %.4f%% .. %.4f%%)" % (pct, k, n, 100 * frac, 100 * lo, 100 * hi))
    # -- the report's throughput kept
    res = os.path.join(base, "report-library")
    p = subprocess.run([sys.executable, c.REPORT_PY, lib_dir, "--out", res, "--orientation"], capture_output=True, text=True)
    r.say("$ report.py %s --out %s --orientation    # exit %d" % (rel(lib_dir), rel(res), p.returncode))
    r.say(p.stdout.strip())
    plot = os.path.join(res, "plots", "validate_loss_library.loss.plot.json")
    by_hand = kept_by_hand(runs)
    if os.path.exists(plot):
        with open(plot) as f:
            spec = json.load(f)
        got = {}
        for line in spec["series"]:
            for point in line["points"]:  # [x, median kept, lowest, highest, label]
                got[float(point[0])] = point[1]
        rows = [["%g%%" % v, "%.2f%%" % by_hand[v], "%.2f%%" % got[v] if v in got else "missing"] for v in by_hand]
        r.say("")
        r.lines += c.table(rows, ["loss", "kept, by hand from the runs", "kept, the report's plot"])
        r.check(all(v in got and abs(got[v] - by_hand[v]) < 1e-6 * max(1, abs(by_hand[v])) + 1e-9 for v in by_hand),
                "the report's throughput kept under loss equals the median of each point over the median of the lowest-loss point, recomputed from the raw runs")
    else:
        r.check(False, "the report wrote no loss plot (%s)" % plot)
    mono = list(by_hand.values())
    r.say("(observation, not a check: kept falls with loss: %s)" % ("yes" if all(x >= y for x, y in zip(mono, mono[1:])) else "no"))
    r.say("")
    # -- the shim
    shim_dir = os.path.join(base, "shim")
    inv = invoke(r, SWEEP["loss_shim"], shim_dir, only=["repeat=1,2"], codes=(0, 1))
    runs = c.runs_of(shim_dir, "validate_loss_shim")
    done = complete(runs)
    r.check(all(any(float(x["bench"]["value"]) == pct for x in done) for pct in (1, 5, 20)),
            "shim: every loss value has a complete run (%d of 8 complete; the others below)" % len(done))
    for x in runs:
        if x["kind"] != "used":
            r.say("  %s: %s%s" % (x["folder"][:34], "not in the report's numbers: " if x["state"] == "complete" else "", "; ".join(x["reasons"])[:140]))
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import udp_shim  # noqa: E402
    rows, allok, exact = [], True, True
    for run in sorted(done, key=lambda x: (float(x["bench"]["value"]), x["bench"]["repeat"])):
        pct = float(run["bench"]["value"])
        if pct == 0:
            continue
        log = os.path.join(shim_dir, "validate_loss_shim", run["folder"], "shim.log")
        counts = json.loads(open(log).read().strip().splitlines()[-1])
        seed = run["bench"]["seed"]
        for direction, s in (("fwd", seed), ("rev", seed + 1)):
            n, k = counts["rx_" + direction], counts["dropped_" + direction]
            ok, frac, lo, hi = c.within_binomial(k, n, pct / 100, LOSS_Z)
            replay = len(udp_shim.decide_drops(s, pct / 100, n))
            allok &= ok
            exact &= (replay == k)
            rows.append(["%g%%" % pct, run["bench"]["repeat"], direction, n, k, "%.3f%%" % (100 * frac), "%.3f%% .. %.3f%%" % (100 * lo, 100 * hi),
                         "within" if ok else "OUTSIDE", replay, "=" if replay == k else "DIFFERS"])
    r.say("Shim (tools/udp_shim.py, one-way 1 KiB messages of the library; the shim's own counters in the run's shim.log):")
    r.lines += c.table(rows, ["loss", "repeat", "dir", "N received", "dropped", "read back", "bound", "", "replayed from seed", ""])
    r.check(allok, "the shim's dropped fraction in each direction read back its configured loss within %g sd" % LOSS_Z)
    r.check(exact, "the shim's dropped count is exactly what its seed gives for N packets (decide_drops(seed, p, N)): a known answer, not a statistic")
    return r


# -------------------------------------------------------------------------------------------------------------- placement

def placement(a):
    r = Result("placement")
    header(r, "tools/bench/validate/validate.py placement")
    r.say("The processes of a run are pinned by `taskset` to the sweep's CPU budget (`cores`). From /proc, by an observer of this script:")
    r.say("every process's Cpus_allowed_list is the budget, every thread was seen on a CPU of the budget, the budget has `cores` CPUs,")
    r.say("no two of them are hardware-thread siblings, and the runner itself is outside it.")
    r.say("")
    base = os.path.join(a.runs_dir, "placement")
    cases = [("tcp_framed (one thread)", SWEEP["known_cost"], "validate_known_cost", ["variant=tcp_framed", "value=8", "repeat=1"]),
             ("mdp_peer (library threads)", SWEEP["loss_library"], "validate_loss_library", ["value=0", "repeat=1"])]
    for label, sweep, name, only in cases:
        runs_dir = os.path.join(base, name)
        inv = invoke(r, sweep, runs_dir, only=only)
        runs = c.runs_of(runs_dir, name)
        # the placement of a run is judged whatever else is wrong with it (a neighbour on the CPUs does not move a process)
        if not r.check(len(complete(runs)) == 1, "%s: one run complete (%s)" % (label, why_not(runs) or "counted")):
            continue
        run = complete(runs)[0]
        b = c.record_of(runs_dir, name, run["folder"])["bench"]
        budget = c.cpulist(b["cpus"])
        watch = inv.watcher.by_run()
        mine = {k: v for k, v in watch.items() if k[0] == run["folder"]}
        r.say("%s: budget %s (cores = %d); runner's own CPUs %s" % (label, b["cpus"], b["cpu_budget"], ",".join(sorted(inv.runner_allowed)) or "unreadable"))
        rows = []
        for (folder, pname), rec in sorted(mine.items()):
            rows.append([pname, ";".join(sorted(rec["allowed"])), ",".join(str(x) for x in sorted(rec["cpus_seen"])), len(rec["threads"]),
                         ",".join(sorted({t[1] for t in rec["threads"]})), rec["samples"]])
        r.lines += c.table(rows, ["process", "Cpus_allowed_list", "CPUs seen", "threads", "thread names", "samples"])
        r.check(len(mine) == 2, "%s: the observer found both processes" % label)
        problems = c.placement_problems(b["cpus"], b["cpu_budget"], {k[1]: v for k, v in mine.items()}, inv.runner_allowed)
        r.check(not problems, "%s: every process is allowed exactly the budget %s and was only ever seen on its CPUs; the budget has %d CPUs, "
                "no two of them siblings; the runner is outside it%s" % (label, b["cpus"], b["cpu_budget"], ("  <- " + "; ".join(problems)) if problems else ""))
        r.check(all(c.cpulist(v) == c.cpulist(b["cpus"]) for v in b["placement"].values()), "%s: the runner's own reading of /proc (bench.placement) agrees" % label)
        r.check(not [f for f in b["flags"] if f["flag"] == "placement"], "%s: no placement flag" % label)
    # runs that cannot be placed
    r.say("")
    r.say("Runs that cannot be placed:")
    for text, cpus in (("a CPU list shorter than the budget (2 CPUs for 4)", "2,4"), ("a CPU that is not on this host (999)", "2,4,6,999")):
        rd = os.path.join(base, "refused-" + cpus.replace(",", "_"))
        inv = invoke(r, SWEEP["known_cost"], rd, only=["variant=tcp_framed", "value=8", "repeat=1"], args=["--cpus", cpus], codes=(3,))
        folders = [d for d in os.listdir(os.path.join(rd, "validate_known_cost")) if os.path.isdir(os.path.join(rd, "validate_known_cost", d))] if os.path.isdir(os.path.join(rd, "validate_known_cost")) else []
        st = json.load(open(os.path.join(rd, "validate_known_cost", folders[0], "status.json"))) if folders else {}
        r.say("  %s: state %s, exit %s: %s" % (text, st.get("state"), inv.code, st.get("reason")))
        r.check(st.get("state") == "refused" and inv.code == 3 and not inv.watcher.by_run(), "%s is refused with its reason, and no process was started" % text)
    return r


# ---------------------------------------------------------------------------------------------------------------- warmup

def rates(runs):
    xs = [x["metrics"]["messages_per_s"] for x in used(runs)]
    return c.median(xs), c.spread_of(xs), len(xs)


def warmup(a):
    r = Result("warmup")
    header(r, "tools/bench/validate/validate.py warmup")
    ramp_ns, ramp_s, work = 400_000, 3, 100_000
    r.say("The responder's request costs W = %d ns; in the ramp stub the first %d s after its first request cost %d ns. The requester's"
          % (work, ramp_s, ramp_ns))
    r.say("window starts after the warm-up: 4 s of an 8 s generation (long), or at its start (none). 64 requests open, 3 repeats.")
    r.say("Stated bound: two rates agree when within %d %% (the sweep's spread limit)." % round(WARMUP_BOUND * 100))
    r.say("")
    base = os.path.join(a.runs_dir, "warmup")
    only = ["value=64"]
    steady = c.stub_dir(os.path.join(base, "stub-steady"), work)
    ramp = c.stub_dir(os.path.join(base, "stub-ramp"), work, ramp_ns, ramp_s)
    slow = c.stub_dir(os.path.join(base, "stub-slow"), ramp_ns)
    out = {}
    for tag, stub in (("steady", steady), ("ramp", ramp)):
        for kind in ("long", "none"):
            rd = os.path.join(base, "%s-%s" % (tag, kind))
            invoke(r, SWEEP["warmup_" + kind], rd, only=only, bench_dir=stub)
            out[(tag, kind)] = rates(c.runs_of(rd, "validate_warmup_" + kind))
    # the two steady rates the ramp is made of: the stub at the slow cost and at the steady cost, same sweep
    rd = os.path.join(base, "slow-long")
    invoke(r, SWEEP["warmup_long"], rd, only=only, bench_dir=slow)
    out[("slow", "long")] = rates(c.runs_of(rd, "validate_warmup_long"))
    r.say("")
    rows = [[tag, kind, "%.0f" % m, "%.1f%%" % (100 * s), n] for (tag, kind), (m, s, n) in sorted(out.items())]
    r.lines += c.table(rows, ["stub", "warm-up", "req/s (median)", "spread", "n"])
    r.say("")
    fast = out[("steady", "long")][0]
    slow_r = out[("slow", "long")][0]
    predicted = (ramp_s * slow_r + (8 - ramp_s) * fast) / 8
    r.say("Known answer for the ramp without warm-up: %d s at the slow cost (%.0f req/s) and %d s at the steady cost (%.0f req/s) over 8 s = %.0f req/s." % (
        ramp_s, slow_r, 8 - ramp_s, fast, predicted))
    near = lambda x, y: abs(x - y) / y <= WARMUP_BOUND  # noqa: E731
    r.check(near(out[("steady", "none")][0], out[("steady", "long")][0]), "steady stub: with and without warm-up agree within %d %% (%.0f vs %.0f)" % (
        round(WARMUP_BOUND * 100), out[("steady", "none")][0], out[("steady", "long")][0]))
    r.check(near(out[("ramp", "long")][0], fast), "ramp stub, warm-up longer than the ramp: the rate is the steady one within %d %% (%.0f vs %.0f)" % (
        round(WARMUP_BOUND * 100), out[("ramp", "long")][0], fast))
    r.check(abs(out[("ramp", "none")][0] - fast) / fast > WARMUP_BOUND, "ramp stub, no warm-up: the rate differs from the steady one by more than %d %% (%.0f vs %.0f, %+.0f %%)" % (
        round(WARMUP_BOUND * 100), out[("ramp", "none")][0], fast, 100 * (out[("ramp", "none")][0] - fast) / fast))
    r.check(near(out[("ramp", "none")][0], predicted), "ramp stub, no warm-up: the rate is the known one within %d %% (%.0f vs predicted %.0f)" % (
        round(WARMUP_BOUND * 100), out[("ramp", "none")][0], predicted))
    return r


# ------------------------------------------------------------------------------------------------------------------ repro

REPRO = [
    ("msgsize_iops", ["variant=tcp_framed,udp_mmsg,unoptimized", "value=64B,1KiB"]),
    ("reqresp_loss", ["variant=unoptimized", "value=1,5"]),
]


def repro(a):
    r = Result("repro")
    header(r, "tools/bench/validate/validate.py repro")
    r.say("Two full invocations (tags A and B, the same tree) of a committed sweep file, --quick (3 s, 3 repeats), a part of its points.")
    r.say("Statistics are the report's own (tools/bench/lib/aggregate.py): the median and spread of each point's repeats; the two")
    r.say("invocations agree at a point when the statistic of their two medians is within the sweep's limit.")
    r.say("")
    base = os.path.join(a.runs_dir, "repro")
    from lib import aggregate as ag  # noqa: E402
    import tomllib
    floor = []
    for name, only in REPRO:
        with open(os.path.join(ROOT, "tools", "bench", "sweeps", name + ".toml"), "rb") as f:
            doc = tomllib.load(f)
        limit = float(str(doc["spread"]["limit"]).rstrip("%")) / 100
        stat = doc["spread"]["statistic"]
        pts = {}
        for tag in ("A", "B"):
            rd = os.path.join(base, tag)
            invoke(r, name, rd, only=only, args=["--quick"], tag=tag)
            pts[tag] = ag.aggregate(c.runs_of(rd, name))
        cmp = subprocess.run([sys.executable, c.RUN_PY, name, "--compare", os.path.join(base, "A", name), os.path.join(base, "B", name)], capture_output=True, text=True)
        r.say("$ run.py %s --compare A/%s B/%s    # exit %d" % (name, name, name, cmp.returncode))
        r.say(cmp.stdout.rstrip())
        rows, ok, excluded = [], True, []
        for key in sorted(pts["A"], key=lambda k: (k[0], k[1])):
            pa, pb = pts["A"][key], pts["B"].get(key)
            if pb is None or not pa["stats"] or not pb["stats"]:
                # a point whose runs the report leaves out has no numbers to compare: its reason is shown (run.py --compare, which
                # reads every complete run, still judges it above)
                why = sorted({x for p in (pa, pb) if p for r in p["runs"] for x in r["reasons"]})
                excluded.append((pa["variant"], ag.value_text(doc["vary"]["parameter"], pa["value"]), "; ".join(why)[:90]))
                continue
            prim = ag.PRIMARY[doc["class"]]
            ma, mb = pa["stats"][prim], pb["stats"][prim]
            diff = ag.spread_of(ag.stats_of([ma["median"], mb["median"]]), stat)
            sa, sb = ag.spread_of(ma, stat), ag.spread_of(mb, stat)
            floor += [s for s in (sa, sb) if s is not None]
            ok &= diff is not None and diff <= limit
            cv = lambda xs: (sum((x - sum(xs) / len(xs)) ** 2 for x in xs) / (len(xs) - 1)) ** 0.5 / (sum(xs) / len(xs))  # noqa: E731
            cvs = [cv([x["metrics"][prim] for x in p["used"]]) for p in (pa, pb) if len(p["used"]) > 1]
            rows.append([pa["variant"], ag.value_text(doc["vary"]["parameter"], pa["value"]), "%.0f (n %d, %.1f%%)" % (ma["median"], ma["n"], 100 * (sa or 0)),
                         "%.0f (n %d, %.1f%%)" % (mb["median"], mb["n"], 100 * (sb or 0)), "%.1f%%" % (100 * (diff or 0)), "%.1f%%" % (100 * max(cvs) if cvs else 0),
                         "within" if diff is not None and diff <= limit else "OUTSIDE"])
        r.lines += c.table(rows, ["variant", "value", "A: median (n, spread)", "B: median (n, spread)", "A vs B", "CV of repeats (worst)", "limit %d%%" % round(limit * 100)])
        for variant, value, why in excluded:
            r.say("not in the report's numbers (both invocations): %s at %s: %s" % (variant, value, why))
        r.check(ok and rows and len(rows) + len(excluded) == len(pts["A"]), "%s: the two invocations agree at every point that has numbers (%d of %d) within the sweep's %s %g %%" % (
            name, len(rows), len(pts["A"]), stat, limit * 100))
        r.check(cmp.returncode == 0, "%s: run.py --compare exits 0" % name)
        r.say("")
    if floor:
        r.say("Noise floor of these repeats (the report's spread statistic, 3 repeats, per point and invocation): median %.1f %%, largest %.1f %%" % (
            100 * c.median(floor), 100 * max(floor)))
    return r


def noise(a):
    r = Result("noise")
    header(r, "tools/bench/validate/validate.py noise")
    r.say("Three invocations of the library's one-way 1 KiB point of msgsize_iops (--quick, 3 repeats each), the CPUs' frequency read from")
    r.say("sysfs (scaling_cur_freq of the CPU each thread was on, every 20 ms) by the observer: does the rate follow the frequency?")
    r.say("")
    base = os.path.join(a.runs_dir, "noise")
    rows, rates, norm = [], [], []
    for tag in ("N1", "N2", "N3"):
        rd = os.path.join(base, tag)
        inv = invoke(r, "msgsize_iops", rd, only=["variant=unoptimized", "value=1KiB"], args=["--quick"], tag=tag)
        watch = inv.watcher.by_run()
        for run in sorted(c.runs_of(rd, "msgsize_iops"), key=lambda x: x["bench"]["repeat"]):
            if run["metrics"] is None:
                continue
            procs = [v for k, v in watch.items() if k[0] == run["folder"]]
            n = sum(p["khz_n"] for p in procs)
            mhz = sum(p["khz_sum"] for p in procs) / n / 1000 if n else float("nan")
            rate = run["metrics"]["messages_per_s"]
            rates.append(rate)
            norm.append(rate / mhz if n else float("nan"))
            rows.append([tag, run["bench"]["repeat"], "%.0f" % rate, "%.0f" % mhz, "%.1f" % (rate / mhz) if n else "n/a", "%.0f" % run["metrics"]["cpu_ns_per_unit"]])
    r.lines += c.table(rows, ["invocation", "repeat", "msg/s", "mean MHz of the CPUs", "msg/s per MHz", "cpu ns/msg"])
    sp, sn = c.spread_of(rates), c.spread_of([x for x in norm if x == x]) if any(x == x for x in norm) else None
    r.say("")
    r.say("range / median over the %d repeats: rate %.1f %%; rate per MHz %s" % (len(rates), 100 * sp, ("%.1f %%" % (100 * sn)) if sn is not None else "not readable"))
    r.check(len(rates) == 9, "nine repeats were taken")
    r.check(sp <= 0.10, "the repeats of this point agree within the sweep's 10 %% range / median (%.1f %%)" % (100 * sp))
    if sn is not None:
        r.say("the frequency %s the spread of the rate (%.1f %% -> %.1f %% when divided by it)" % ("explains" if sn < 0.5 * sp else "does not explain", 100 * sp, 100 * sn))
    return r


# ------------------------------------------------------------------------------------------------------------------ netem

def netem(a):
    r = Result("netem")
    header(r, "tools/bench/validate/netem_readback.py --dry-run")
    p = subprocess.run([sys.executable, os.path.join(HERE, "netem_readback.py"), "--dry-run"], capture_output=True, text=True)
    r.say(p.stdout.rstrip())
    r.check(p.returncode == 0, "the dry run lists the commands and changes nothing (exit %d)" % p.returncode)
    r.say("(owner-run, root: pending, O-067; this check is not run here)")
    return r


def fresh_take(runs_dir, name):
    """A take is a take: the runs of an earlier one (another tree, other run ids) in the check's folder are not this check's."""
    shutil.rmtree(os.path.join(runs_dir, name), ignore_errors=True)


CHECKS = {"calibrate": calibrate, "loss": loss, "placement": placement, "warmup": warmup, "repro": repro, "noise": noise, "netem": netem}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    ap.add_argument("checks", nargs="+", choices=list(CHECKS) + ["all"])
    ap.add_argument("--runs-dir", default=os.path.join(ROOT, "runs", "validate"))
    ap.add_argument("--out")
    a = ap.parse_args(argv)
    a.runs_dir = os.path.abspath(a.runs_dir)
    if subprocess.run(["git", "-C", ROOT, "diff", "--quiet", "HEAD"]).returncode != 0:
        # the report leaves out every run of a dirty tree (flag dirty_tree), and a check would find no run to judge
        print("validate.py: tracked files differ from HEAD: commit or stash first (the runs of a dirty tree are flagged and left out)", file=sys.stderr)
        return 2
    names = list(CHECKS) if "all" in a.checks else a.checks
    bad = 0
    for n in names:
        fresh_take(a.runs_dir, n)
        r = CHECKS[n](a)
        print(r.text())
        sys.stdout.flush()
        if a.out:
            os.makedirs(a.out, exist_ok=True)
            with open(os.path.join(a.out, n + ".txt"), "w") as f:
                f.write(r.text())
        bad += 0 if r.ok else 1
    print("%d of %d checks failed" % (bad, len(names)) if bad else "all %d checks passed" % len(names))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
