#!/usr/bin/env python3
"""run.py SWEEP...: runs a sweep end to end and writes runs/<sweep>/<run-id>/ (git-ignored) for every run.

  SWEEP                a sweep name (tools/bench/sweeps/NAME.toml) or a path
  --dry-run            print what would run (environment checks, CPU set, command lines) and start nothing
  --read-back          with --dry-run: also run the read-only `check` commands of the environment and say `would be REFUSED: <why>` for a
                       run the runner would refuse (what the suite's preflight reads; no `up` or `down` is ever run)
  --only variant=A,B | value=V,W | repeat=N,M     run a part of the sweep (repeatable)
  --quick              shorten the sweep (1 s, 0.5 s warm-up, 1 repeat: the suite's quick scale): recorded in every run as the flag `quick_override`, never a result
  --smoke              the same windows for the tests and the suite's smoke profile: recorded in every run as the flag `smoke_override`, never eligible
                       and never in a median, not even in orientation mode (a quick run is an orientation number)
  --parallel N         recorded: this invocation runs beside N-1 other items of the suite, each on CPUs of its own (the suite's `--jobs N`, only with its quick
                       scale or smoke profile): every run carries the flag `parallel_override` (environment), is never eligible and never a result
  --runs-dir DIR       where the runs go (default runs/); --tag T names an invocation (a second invocation of the same tree
                       has the same run ids and is skipped as complete; a tag makes it another one); --force runs again
  --compare A B        compare two runs/<sweep> folders (two invocations) within the sweep's `[spread]`; exit 1 when it is exceeded
  --require-performance   refuse runs unless the host is on mains power in the performance profile with the performance governor
                       (default: such a host runs and every run is marked orientation_only; the runner never changes the profile)
  --cpus LIST          the CPUs to pin to (default: one hardware thread per physical core, the performance cores first)
  --peer P  --bench-dir D  --original-peer P  --build-dir D  --no-build   the programs (default: tools/bench_build.sh)
  --repo DIR           the checkout the programs were built from (default: this one): its commit and dirty state name the build in every run id, record
                       and flag. With --peer and --build-dir it names a second build of the same variant; give its runs a --runs-dir of their own

For each run: the `check` commands of tools/env must hold (a run whose check differs or cannot be read is REFUSED; the runner
never runs `up` or `down`: those are the owner's), then the processes start pinned with taskset, with the collectors attached,
warm up, measure, drain and are torn down; the run record (run.json, series.csv) is built, validated and given a `bench`
section with the power state, the flags and the eligibility. A run that fails kills every child. A finished run is skipped when
the sweep is run again.

Exit status: 0 every run complete (or skipped), 1 a run failed or an error, 2 usage, 3 some runs refused (the reasons are
printed), 130 interrupted.
"""
import argparse
import shlex
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "collect"))
import sweep as sw  # noqa: E402
from lib import execute, hostenv, procs, runner, spread, store  # noqa: E402

ROOT = hostenv.ROOT


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    ap.add_argument("sweeps", nargs="*")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--only", action="append")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--smoke", action="store_true")
    ap.add_argument("--read-back", action="store_true")
    ap.add_argument("--parallel", type=int, default=1, metavar="N")
    ap.add_argument("--runs-dir", default=os.path.join(ROOT, "runs"))
    ap.add_argument("--tag", default="")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--compare", nargs=2, metavar=("A", "B"))
    ap.add_argument("--require-performance", action="store_true")
    ap.add_argument("--cpus")
    ap.add_argument("--peer")
    ap.add_argument("--bench-dir")
    ap.add_argument("--original-peer")
    ap.add_argument("--build-dir")
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--noise-limit", type=float, default=runner.NOISE_LIMIT, help="busy share of the run's CPUs before a run above which a neighbour is flagged")
    ap.add_argument("--grace", type=float, default=60.0, help="seconds beyond the duration before a run is declared stuck")
    ap.add_argument("--noise-seconds", type=float, default=0.5, help=argparse.SUPPRESS)
    ap.add_argument("--env-dir", default=hostenv.ENV_DIR, help=argparse.SUPPRESS)
    ap.add_argument("--repo", help="the checkout the programs were built from: it names the build in run ids, records and flags")
    ap.add_argument("--no-record", action="store_true", help="orchestration only: no collectors and no run record (the self-tests use it)")
    return ap


def load_sweep(name):
    path = name if os.path.exists(name) else os.path.join(sw.SWEEPS, name + ".toml")
    try:
        return sw.load(os.path.abspath(path))
    except sw.SweepError as e:
        for line in e.errors:
            print(line, file=sys.stderr)
        raise SystemExit(1)


def banner(lines):
    print(runner.BANNER)
    for l in lines:
        print("*  " + l)
    print(runner.BANNER)


def dry_run(r, runs, selected_total):
    from lib.execute import PLACEHOLDER, fill

    class Sym:
        def addr(self, n):
            return "127.0.0.1:<port-%s>" % n
        port = type("P", (), {"__getitem__": lambda self, n: "<port-%s>" % n})()

    print("# dry run: nothing is started; ports are chosen when the processes start; rates of an offered load are shown for a"
          " calibrated maximum of 1000000 msg/s")
    for i, run in enumerate(runs, 1):
        rid = r.rid(run)
        rdir = store.run_dir(r.runs_dir, r.sweep.name, rid)
        print("[%d/%d] %s  -> %s  (%s)" % (i, len(runs), rid, rdir, store.state_of(rdir) or "new"))
        try:
            r.static_refusal(run)
        except execute.Refused as e:
            print("  would be REFUSED: %s" % e)
            continue
        cpus = hostenv.parse_cpulist(r.a.cpus) if r.a.cpus else hostenv.choose_cpus(run["cpu_budget"], r.allowed)[0]
        if not cpus:
            print("  would be REFUSED: no CPU set for a budget of %d" % run["cpu_budget"])
            continue
        if r.a.read_back:
            try:
                r.readback(run)
            except execute.Refused as e:
                print("  would be REFUSED: %s" % e)
                continue
            print("  read-back: every check holds")
        r.cpu_text = hostenv.format_cpulist(cpus)
        for cmd in run["environment"]["check"]:
            print("  check    " + " ".join(hostenv.check_argv(cmd, cpus, r.relax)))
        print("  cpus     %s (budget %d); power: %s" % (r.cpu_text, run["cpu_budget"], "; ".join(hostenv.power_state(cpus)["reasons"]) or "performance state"))
        if run["build"]:
            print("  build    " + " ".join(run["build"]))
        for d in run["drivers"]:
            print("  driver   %s" % d)
        values = {"bin": {k: "<%s>" % k for k in ("mdp_peer", "tcp_framed", "udp_mmsg", "original_peer")}, "out": rdir, "ref": 1000000.0,
                  "size": int(run["params"]["size"]) if isinstance(run["params"]["size"], (int, float)) else 0, "ep": Sym()}
        for pr in run["processes"]:
            argv = [fill(a, values) for a in pr["argv"]]
            pre = procs.prefix(r.cpu_text, pr.get("namespace"), line_buffered=run["variant"] == "original")
            print("  %-6s   %s" % (pr["name"], shlex.join(pre + argv)))


def main(argv=None):
    a = parser().parse_args(argv)
    for name in ("peer", "bench_dir", "original_peer", "build_dir", "runs_dir", "env_dir", "repo"):
        if getattr(a, name):
            setattr(a, name, os.path.abspath(getattr(a, name)))  # the processes run from the repository root
    if a.compare:
        if len(a.sweeps) != 1:
            print("run.py: --compare A B needs the sweep name (for its spread)", file=sys.stderr)
            return 2
        s = load_sweep(a.sweeps[0])
        lines, ok = spread.compare(a.compare[0], a.compare[1], s.spread[0], s.spread[1])
        print("\n".join(lines))
        print("two invocations of %s: %s within %s %g%%" % (s.name, "agree" if ok else "DO NOT agree", s.spread[0], s.spread[1]))
        return 0 if ok else 1
    if not a.sweeps:
        parser().print_usage(sys.stderr)
        return 2
    status = 0
    if a.smoke and a.quick:
        print("run.py: --smoke and --quick are exclusive", file=sys.stderr)
        return 2
    if a.read_back and not a.dry_run:
        print("run.py: --read-back goes with --dry-run", file=sys.stderr)
        return 2
    if a.parallel < 1 or (a.parallel > 1 and not (a.quick or a.smoke)):
        print("run.py: --parallel N (N at least 1) goes with --quick or --smoke: runs taken beside other work are never results", file=sys.stderr)
        return 2
    for name in a.sweeps:
        s = load_sweep(name)
        r = runner.Runner(a, s)
        r.apply_quick()
        runs = r.runs()
        if not runs:
            print("%s: no run selected" % s.name)
            continue
        if a.dry_run:
            dry_run(r, runs, len(runs))
            continue
        status = max(status, sweep_main(r, runs))
    return status


def sweep_main(r, runs):
    s = r.sweep
    cpus = hostenv.parse_cpulist(r.a.cpus) if r.a.cpus else (hostenv.choose_cpus(runs[0]["cpu_budget"], r.allowed)[0] or [])
    power = hostenv.power_state(cpus)
    head = ["%s: %d runs (%s, class %s, repeats %d, duration %gs, warm-up %gs)" % (s.name, len(runs), ", ".join(s.variants), s.klass, s.repeats, s.duration_s, s.warmup_s),
            "tree %s%s; runs in %s" % (r.git["commit"][:12], " DIRTY (flagged in every run)" if r.git["dirty"] else "", r.sweep_dir)]
    if r.quick:
        head.append("%s override (%gs, warm-up %gs, %d repeats): recorded in every run; never a result" % (
            "SMOKE" if r.a.smoke else "QUICK", r.quick["duration_s"], r.quick["warmup_s"], r.quick["repeats"]))
    if power["orientation_only"]:
        head.append("ORIENTATION ONLY: " + "; ".join(power["reasons"]))
        head.append("the numbers of these runs are not results (the runner never changes the profile; --require-performance refuses instead)")
    banner(head)
    procs.install_signal_handlers(lambda name: (_ for _ in ()).throw(runner.Interrupted(name)))
    counts = {}
    try:
        for i, run in enumerate(runs, 1):
            res = r.process_run(run, i, len(runs))
            counts[res] = counts.get(res, 0) + 1
    except runner.Interrupted as e:
        print("interrupted by %s: children killed, the run is marked incomplete" % e)
        return 130
    finally:
        procs.kill_all()
        os.sched_setaffinity(0, r.allowed)
    print("%s: %s" % (s.name, ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items()))))
    if r.orientation_seen:
        banner(["ORIENTATION ONLY: " + "; ".join(sorted(r.orientation_seen)), "not results"])
    if counts.get("failed"):
        return 1
    return 3 if counts.get("refused") else 0


if __name__ == "__main__":
    sys.exit(main())
