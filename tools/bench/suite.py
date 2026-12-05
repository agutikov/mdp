#!/usr/bin/env python3
"""suite.py SUBCOMMAND ...: the benchmark suite's collection phase (`./run_benchmarks.sh` is a one-line wrapper of this).

  preflight [DATA]      read (never change) the state of the host: power, profile, governor, load, disk, programs, the build, the tree, and for
                        each item that needs a root step the runner's own read-back; print it, the label every number will carry and the root
                        commands that would turn skipped items on (given, never run). With DATA: also <DATA>/preflight.json and .txt
  plan                  the ordered items with their run counts and what each would do on this host
  run                   the collection phase: every item of tools/bench/suite.toml, one at a time, in manifest order (with --jobs N: independent items at the same time, each
                        on CPUs of its own), into a new data directory runs/suite-<label>-<commit12>[-dirty|-smoke|-quick][-par<N>]-<n>/ (the state is <DATA>/suite.json,
                        written after every item)
  run --resume DATA     go on in a directory: finished items are skipped, failed ones retried, `not run (environment not confirmed)` ones
                        read again; refused (exit 2) when the commit, the manifest, the profile, the scale, the jobs or the variants differ from the directory's
  check DATA            every item has data or an explicit outcome: no silent gap (exit 0 ok, 1 a problem, 2 not a data directory)
  report DATA [--out DIR] [--check]
                        the processing phase: `check` first (its verdict heads the report), the noise bound, the tables and plots, the readers, the annotations;
                        writes <DATA>/report/ from the directory only; --check makes it again and compares byte for byte (exit 1 when different)
  compare A B [--out FILE] [--across-states] [--across-scales]
                        two result sets (a data directory with a report, or a committed results/ folder) point by point against the noise bound; a quick-scale set
                        or one taken in parallel is compared with a set taken another way only under --across-scales
  all                   preflight, run and report, in that order, in one new data directory (the options of run)

run options: --profile full|smoke (smoke: the items that have a `smoke` entry, the runner's --smoke override, never results), --scale full|quick
(quick: a pass over every sweep item the full profile runs, in the same order, that fits its budget by construction (`plan` prints the computed bound): each sweep at ONE point (the
middle value, every variant of it) and its first repeat with the runner's --quick override (1 s of load, 0.5 s warm-up inside it), one take of the profile jobs of the quick selection
(the others are `not selected (quick)`) with the profile tool's short windows, the probe in its quick form; the validation checks (when taken) have no short form and run as at the full
scale; the label of every number is `QUICK SCALE: not results; ...`, the noise bound is not derived from quick takes; exclusive with --profile smoke; plan shows it), --jobs N (default 1; at the quick scale the default is one lane for each 5 cores the host lets a lane take, at most 8, none on a host with room for fewer than two lanes, so
`all --scale quick` is parallel without a flag and `--jobs 1` runs one item at a time; N > 1 takes independent items at the same time, each pinned to the CPUs of its lane: only with --scale quick or
--profile smoke, refused (exit 2) at the full scale: parallel numbers are never results, the label of every number adds `PARALLEL xN: not results`, the directory name `-par<N>`, every run of a lane is
flagged `parallel_override`; an item that needs more cores than its lane has runs in the lane anyway, its processes sharing the lane's CPUs (flag `cpu_overcommit`); the build, the captures, the
validation checks, the probe, the drift guard and an item that needs a root step run alone; N is capped to the cores the host has for lanes; an item that fails in a lane is taken again alone at the end
of the pass (recorded as `retaken_alone` and listed); plan shows the lanes and, per item, the lane and what it waits for; the lanes' runners build nothing, so the item `build` or --no-build is needed), --variants A,B,
--group G,.., --item ID,.. (an item that is off by default runs when it is named), --with-validate (the seven validate-* checks of the harness are off by default: each is recorded `not run (off by
default: --with-validate)`, an outcome `check` accepts, and the report says the environment was not judged; the flag takes them, in a new directory or in a resume), --label NAME (the build under test; default unoptimized), --peer/--bench-dir/--build-dir/--original-peer (the
programs, as the runner takes them), --no-build, --allow-dirty (development: every run is flagged `dirty_tree`), --redo ITEM,.. (the item's data
goes to aside/ and it is taken again), --include-skipped ITEM,.. (attempt an item a finding makes fail), --reference COMMIT (recorded).

Exit status of run: 0 no item failed (items `not run` are outcomes, listed at the end); 1 an item failed after its retries; 2 refused to start;
130 interrupted (the state is saved, the item that was running is `interrupted`: --resume). The suite never runs a root command and never changes the host: it reads it and prints
what the owner would run. A failed item is run once more; a run flagged `noisy_neighbour`, `dirty_tree`, `environment_changed` or a change of the
power state while the item ran is moved to aside/ and taken again once (in a lane of --jobs a neighbour is not a reason: the other lanes are what runs beside it). Nothing here reads a clock to decide anything.
"""
import argparse
import json
import os
import queue
import shlex
import shutil
import signal
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import hostenv, runner, store, suite_data, suite_host, suite_manifest as sm, suite_schedule, suite_select  # noqa: E402
from lib import suite_report_build as rb, suite_report_compare as rc_  # noqa: E402
import run as run_tool  # noqa: E402

ROOT = sm.ROOT
PY = sys.executable
SET_ASIDE_FLAGS = ("noisy_neighbour", "dirty_tree", "environment_changed")
INTERRUPTED_STATUS = (130, -signal.SIGINT, -signal.SIGTERM)   # how a command ends that was stopped by an interrupt: the runner's own 130, or killed by the signal (Ctrl-C reaches the whole group)
CAPTURE_TIMEOUT = 120


# ----------------------------------------------------------------------------------------------------------------------- arguments

def add_host_args(p):
    p.add_argument("--peer", help="mdp_peer to run (default: the benchmark build's)")
    p.add_argument("--bench-dir", help="the directory of tcp_framed and udp_mmsg")
    p.add_argument("--build-dir")
    p.add_argument("--original-peer")
    p.add_argument("--no-build", action="store_true", help="build nothing: the programs are given")
    p.add_argument("--label", help="the build under test (names the data directory; default unoptimized)")
    p.add_argument("--profile", choices=("full", "smoke"), help="default full")
    p.add_argument("--scale", choices=sm.SCALES, help="default full; quick: one point of every sweep item, a named subset of the profile jobs, bounded to the budget of the manifest (never results)")
    p.add_argument("--jobs", type=int, metavar="N", help="default 1, at --scale quick one lane for each 5 cores the host lets a lane take (at most 8); N > 1 runs independent items at the same time, each on the CPUs of its lane (only with --scale quick or --profile smoke: never results)")
    p.add_argument("--variants", help="A,B: only these variants of the sweeps")
    p.add_argument("--group", help="G,..: only the items of these groups")
    p.add_argument("--item", help="ID,..: only these items (an item that is off by default runs when named)")
    p.add_argument("--with-validate", action="store_true", help="also take the seven validate-* checks of the harness (off by default; an item named with --item runs without it)")
    p.add_argument("--manifest", default=sm.MANIFEST, help=argparse.SUPPRESS)
    p.add_argument("--env-dir", help=argparse.SUPPRESS)
    p.add_argument("--repo", help=argparse.SUPPRESS)
    p.add_argument("--runner-arg", action="append", default=[], help=argparse.SUPPRESS)
    p.add_argument("--tool", action="append", default=[], help=argparse.SUPPRESS)  # NAME=PATH replaces tools/bench/run.py etc. (the self-tests)
    p.add_argument("--out-root", default=os.path.join(ROOT, "runs"), help=argparse.SUPPRESS)
    p.add_argument("--noise-seconds", type=float, default=0.5, help=argparse.SUPPRESS)


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    sub = ap.add_subparsers(dest="cmd")
    p = sub.add_parser("preflight")
    p.add_argument("data", nargs="?")
    add_host_args(p)
    p = sub.add_parser("plan")
    add_host_args(p)
    p = sub.add_parser("run")
    add_host_args(p)
    p.add_argument("--resume", metavar="DATA")
    p.add_argument("--allow-dirty", action="store_true")
    p.add_argument("--redo")
    p.add_argument("--include-skipped")
    p.add_argument("--reference")
    p = sub.add_parser("check")
    p.add_argument("data")
    p.add_argument("--complete", action="store_true")
    p.add_argument("--group")
    p.add_argument("--manifest", default=sm.MANIFEST, help=argparse.SUPPRESS)
    p.add_argument("--annotations", help="a directory of annotations instead of tools/bench/annotations")
    p = sub.add_parser("report")
    p.add_argument("data")
    p.add_argument("--out", help="where the report goes (default <DATA>/report)")
    p.add_argument("--check", action="store_true", help="write nothing: make the report again and compare it, byte for byte, with what is there")
    p.add_argument("--annotations", help="a directory of annotations instead of tools/bench/annotations (another build has its own notes)")
    p.add_argument("--noise", metavar="FILE", help="a noise bound to use as given, for a directory that has no takes B and C (the report says it was not derived)")
    p.add_argument("--manifest", default=sm.MANIFEST, help=argparse.SUPPRESS)
    p = sub.add_parser("compare")
    p.add_argument("a")
    p.add_argument("b")
    p.add_argument("--out", metavar="FILE", help="write the comparison here (default: standard output)")
    p.add_argument("--across-states", action="store_true", help="also compare points taken in different power states (marked), instead of leaving them out")
    p.add_argument("--across-scales", action="store_true", help="compare a quick-scale set with a full-scale one (refused otherwise; the comparison is marked)")
    p = sub.add_parser("all")
    add_host_args(p)
    p.add_argument("--allow-dirty", action="store_true")
    p.add_argument("--redo")
    p.add_argument("--include-skipped")
    p.add_argument("--reference")
    p.add_argument("--resume", metavar="DATA", help=argparse.SUPPRESS)
    return ap


def defaults(a):
    a.profile = a.profile or "full"
    a.label = a.label or "unoptimized"
    a.scale = a.scale or "full"
    a.jobs_given = a.jobs is not None


def choose_jobs(a, m):
    """The number of items taken at the same time when `--jobs` is not given. At the quick scale, where the numbers are never results, parallelism is the first lever of a pass that
    fits its budget: one lane for each `suite_schedule.LANE_CORES` cores the host lets a lane take (at most `MAX_DEFAULT_LANES`), none on a host with room for fewer than two lanes,
    without `taskset`, or when the runners of the lanes could not be given programs (no item `build` among the selected and no `--no-build`). At the full scale and with the smoke profile: 1."""
    if a.jobs is not None:
        return
    a.jobs = 1
    if a.scale != "quick" or a.profile == "smoke" or shutil.which("taskset") is None:
        return
    if not (getattr(a, "no_build", False) or any(i["kind"] == "build" for i in sm.select(m, csv(getattr(a, "group", None)), csv(getattr(a, "item", None))))):
        return
    pool, _ = suite_schedule.host_cores()
    a.jobs = suite_schedule.default_jobs(pool)


def exclusive(a):
    """True (and says so) when the smoke profile and the quick scale are asked for together: two different shortenings of the same runs."""
    if a.profile == "smoke" and a.scale == "quick":
        print("suite: --profile smoke and --scale quick are exclusive (the smoke profile is the nine items that have a smoke entry at the runner's smoke override; the quick scale is all the "
              "items of the full profile at its quick override)", file=sys.stderr)
        return True
    return False


def jobs_refused(a):
    """True (and says why) when `--jobs` is not allowed: below 1, or above 1 at the full scale of the full profile (concurrent items share the CPUs' caches, the loopback, the memory bandwidth
    and the power budget, so every number would be invalid: parallel numbers are never results)."""
    if a.jobs < 1:
        print("suite: --jobs %d: at least 1" % a.jobs, file=sys.stderr)
        return True
    if a.jobs > 1 and a.scale != "quick" and a.profile != "smoke":
        print("suite: --jobs %d is refused at the full scale: items that run at the same time share the caches, the loopback, the memory bandwidth and the power budget of the host, "
              "so every number taken beside another would be invalid; --jobs goes with --scale quick or --profile smoke (numbers that are never results)" % a.jobs, file=sys.stderr)
        return True
    if a.jobs > 1 and shutil.which("taskset") is None:
        print("suite: --jobs %d pins each item to the CPUs of its lane with taskset (util-linux), which is not installed" % a.jobs, file=sys.stderr)
        return True
    return False


def own_original_build(a):
    """True when an item that runs the original would build it itself (no program was given): it then runs alone, as the runner builds into one directory."""
    return not (a.no_build or a.original_peer)


def switches_of(a):
    """The groups of items turned on by the flags of `a` (`--with-validate`)."""
    return {"validate"} if getattr(a, "with_validate", False) else set()


def schedule_for(m, a, items, state, include=()):
    """The schedule (suite_schedule.make) of the items that would run on this host, for the options of `a`: lanes, what runs alone, what waits for what (an item that is off is not in it)."""
    pool, reserved = suite_schedule.host_cores()
    running = []
    for i in items:
        it = {k: v for k, v in i.items() if k != "skip"} if i["id"] in include else i
        if sm.item_status(m, it, state, a.profile, csv(a.variants), switches_of(a), csv(a.item), a.scale)[0] == sm.RAN:
            running.append(i)
    return suite_schedule.make(running, a.jobs, pool, reserved, own_original_build(a))


def args_from(extra, a):
    """The program paths a directory was started with, back into the arguments (a resume takes the recorded ones)."""
    for flag, name in (("--peer", "peer"), ("--bench-dir", "bench_dir"), ("--build-dir", "build_dir"), ("--original-peer", "original_peer")):
        setattr(a, name, extra[extra.index(flag) + 1] if flag in extra else None)
    a.no_build = "--no-build" in extra


def csv(text):
    return [x for x in (text or "").split(",") if x]


def tools_of(a):
    out = {}
    for t in a.tool:
        name, _, path = t.partition("=")
        out[name] = os.path.abspath(path)
    return out


def runner_args_of(a):
    out = []
    for flag, val in (("--peer", a.peer), ("--bench-dir", a.bench_dir), ("--build-dir", a.build_dir), ("--original-peer", a.original_peer),
                      ("--env-dir", a.env_dir), ("--repo", a.repo)):
        if val:
            out += [flag, os.path.abspath(val)]
    if a.no_build:
        out.append("--no-build")
    return out + list(a.runner_arg)


def load_manifest(path):
    try:
        return sm.load(path)
    except sm.ManifestError as e:
        print("suite: the manifest is invalid:", file=sys.stderr)
        for line in e.errors:
            print("  " + line, file=sys.stderr)
        return None


def tool_path(tools, rel):
    return tools.get(os.path.basename(rel), os.path.join(ROOT, rel))


# ------------------------------------------------------------------------------------------------------------------------- the host

def label_for(profile, state, scale="full", jobs=1):
    base = sm.label_of(state)
    if scale == "quick":
        label = sm.label_for_scale(base, scale)
    elif profile != "smoke":
        label = base
    else:
        label = sm.LABEL_SMOKE + ("" if base == sm.LABEL_RESULTS else "; " + base)
    return sm.with_parallel(label, jobs)


def host_state(m, items, a, runs_dir, extra, tools, git):
    build_dir = os.path.abspath(a.build_dir) if a.build_dir else os.path.join(ROOT, "build", "bench-release")
    info = suite_host.build_info(build_dir)
    build_text = "%s %s (%s)" % (a.label, git["commit"][:12], ("%s O%s, %s" % (info["buildtype"], info["optimization"], info["compiler"])) if info["available"] else "not built yet")
    tree = "unknown" if git["dirty"] is None else ("dirty" if git["dirty"] else "clean")
    state, details = suite_host.read_state(m, items, runs_dir, build_text, tree, tool_path(tools, "tools/bench/run.py"), extra, a.label)
    return state, details, info


def preflight_text(m, state, details, items, profile, scale="full", jobs=1):
    text = sm.format_preflight(m, state, items)
    text += "\n" + suite_host.programs_text(details["programs"]) + "\n"
    for need, why in sorted(details["not_ready"].items()):
        text += "not confirmed: %s: %s\n" % (need, why)
    if profile == "smoke":
        text += "\nSMOKE: not results (the runner's smoke override shortens every run)\n"
    if jobs > 1:
        text += "\n%s (up to %d items run at the same time, each on CPUs of its own; every run of a lane is flagged parallel_override)\n" % (sm.label_parallel(jobs), jobs)
    if scale == "quick":
        text += "\nQUICK SCALE: not results (every item of the full profile is run, each shortened: the runner's quick override for the sweeps, short windows for the profile jobs; "\
                "the validation checks (with --with-validate) and the probe have no short form and run as they do at the full scale)\n"
    return text


def cmd_preflight(a):
    defaults(a)
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    choose_jobs(a, m)
    if exclusive(a) or jobs_refused(a):
        return 2
    if not os.path.isdir(hostenv.sysroot()):
        print("suite: %s cannot be read: the state of the host is unknown" % hostenv.sysroot(), file=sys.stderr)
        return 2
    git = runner.git_state(a.repo or ROOT)
    tools, extra = tools_of(a), runner_args_of(a)
    state, details, info = host_state(m, m.items, a, os.path.join(a.out_root, "preflight"), extra, tools, git)
    jobs = a.jobs
    if jobs > 1:  # the label names the lanes the host allows
        sched = schedule_for(m, a, m.items, state)
        if sched["refused"]:
            print("suite: " + sched["refused"], file=sys.stderr)
            return 2
        jobs = sched["n"]
    text = preflight_text(m, state, details, m.items, a.profile, a.scale, jobs)
    print(text, end="")
    if a.data:
        os.makedirs(a.data, exist_ok=True)
        with open(os.path.join(a.data, "preflight.txt"), "w") as f:
            f.write("label: %s\n\n%s" % (label_for(a.profile, state, a.scale, jobs), text))
        with open(os.path.join(a.data, "preflight.json"), "w") as f:
            json.dump({"label": label_for(a.profile, state, a.scale, jobs), "state": state, "details": details}, f, indent=1)
            f.write("\n")
    return 0


def cmd_plan(a):
    defaults(a)
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    choose_jobs(a, m)
    if exclusive(a) or jobs_refused(a):
        return 2
    if not os.path.isdir(hostenv.sysroot()):
        print("suite: %s cannot be read: the state of the host is unknown" % hostenv.sysroot(), file=sys.stderr)
        return 2
    git = runner.git_state(a.repo or ROOT)
    tools, extra = tools_of(a), runner_args_of(a)
    items = sm.select(m, csv(a.group), csv(a.item))
    state, details, info = host_state(m, items, a, os.path.join(a.out_root, "plan"), extra, tools, git)
    pool, reserved = suite_schedule.host_cores() if a.jobs > 1 or a.scale == "quick" else (None, None)
    print(sm.format_plan(m, state, csv(a.group), csv(a.item), a.profile, csv(a.variants), a.scale, a.jobs, pool, reserved, own_original_build(a), switches_of(a)), end="")
    return 0


# ------------------------------------------------------------------------------------------------------------------------ running

def on_term(signum, frame):
    raise KeyboardInterrupt


class Collection:
    """One run (or resume) of the collection phase over a data directory."""

    def __init__(self, a, m, data, state, details, git, build):
        self.a, self.m, self.data, self.state, self.details, self.git, self.build = a, m, data, state, details, git, build
        doc = data.doc
        self.profile = doc["profile"]
        self.scale = doc.get("scale", "full")
        self.variants = doc["variants"]
        self.runner_args = doc["runner_args"]
        self.tools = {k: v for k, v in doc["tools"].items()}
        self.no_build = "--no-build" in self.runner_args
        self.include = set(doc["include_skipped"])
        self.switches = set(doc.get("switches", []))   # the groups of items turned on in this directory (`--with-validate`), kept by a resume
        self.groups, self.ids = csv(a.group), csv(a.item)
        self.redo = set(csv(getattr(a, "redo", None)))
        self.label = doc["label"]
        self.failed = []
        self.allow_dirty = bool(getattr(a, "allow_dirty", False)) or bool(doc["build"]["dirty"])  # a dirty tree was asked for: its flag is not a reason to retake
        self.jobs = doc.get("jobs", 1)
        self.lane_failed = {}   # id -> (lane, why) of the items that failed in a lane: taken again alone at the end of the pass
        self.lanes = [{"name": suite_schedule.lane_name(k), "cpus": c} for k, c in enumerate(doc.get("lanes") or [])]
        self.lane_cores = doc.get("lane_cores", 0)
        self.own_original_build = not (self.no_build or "--original-peer" in self.runner_args)
        self.stop = threading.Event() if self.jobs > 1 else None   # set when the suite is interrupted: the items taken at the same time end their commands
        self.say_lock = threading.Lock()
        self.alone_cache = {}

    # ---------------------------------------------------------------------------------------------------- decisions
    def decide(self, item):
        if (self.groups and item["group"] not in self.groups) or (self.ids and item["id"] not in self.ids):
            return sm.NOT_SELECTED, "not selected (selection)"
        it = {k: v for k, v in item.items() if k != "skip"} if item["id"] in self.include else item
        return sm.item_status(self.m, it, self.state, self.profile, self.variants, self.switches, set(self.ids) | self.redo, self.scale)   # an item named (--item, --redo) is on whatever its switch

    def tool(self, rel):
        return tool_path(self.tools, rel)

    # ------------------------------------------------------------------------------------------------------ commands
    def say(self, text):
        """One line of the suite's own output (items taken at the same time never split a line)."""
        with self.say_lock:
            print(text, flush=True)

    def runner_argv(self, item, entry, lane=None):
        only = list(entry.get("only", []))
        if self.profile == "smoke" and item.get("smoke", {}).get("only") is not None:
            only = list(item["smoke"]["only"])
        elif self.scale == "quick":   # one point of the entry, its first repeat (suite_manifest.quick_only)
            only = sm.quick_only(entry)
        argv = [PY, self.tool("tools/bench/run.py"), entry["sweep"]]
        for o in only:
            argv += ["--only", o]
        argv += ["--runs-dir", self.data.p(entry.get("dir", "runs"))]
        if entry.get("tag"):
            argv += ["--tag", entry["tag"]]
        if self.profile == "smoke":
            argv.append("--smoke")
        if self.scale == "quick":
            argv.append("--quick")
        if lane:  # beside other items: recorded in every run, and the programs are built once before (the item `build`), never by two runners at the same time
            argv += ["--parallel", str(self.jobs), "--no-build"]
        if self.variants:
            argv = self.restrict_variants(argv, entry)
        return argv + self.runner_args if argv else None

    def argvs(self, item, lane=None):
        """The runner invocations of a sweep or drift item (an entry none of whose runs are of the variants asked for has none)."""
        return [av for av in (self.runner_argv(item, e, lane) for e in item["runs"]) if av]

    @staticmethod
    def pinned(argv, lane):
        """The command of an item taken in a lane: under `taskset -c CPUS`, so that the runner (or the profile tool) chooses its CPUs among the lane's."""
        return argv if lane is None else ["taskset", "-c", hostenv.format_cpulist(lane["cpus"])] + list(argv)

    def restrict_variants(self, argv, entry):
        """`--variants` keeps the entry's own `variant=` selection when it has one: the intersection is the entry's variants that were asked for;
        None when that leaves no variant."""
        if not self.variants:
            return argv
        out, i, seen = [], 0, False
        while i < len(argv):
            if argv[i] == "--only" and argv[i + 1].startswith("variant="):
                seen = True
                keep = [v for v in argv[i + 1][len("variant="):].split(",") if v in self.variants]
                if not keep:
                    return None
                out += ["--only", "variant=" + ",".join(keep)]
                i += 2
                continue
            out.append(argv[i])
            i += 1
        if not seen:
            out += ["--only", "variant=" + ",".join(self.variants)]
        return out

    def expected(self, argv):
        """(sweep folder, [run ids]) the invocation covers, from the runner's own planning (no process, no clock)."""
        a = run_tool.parser().parse_args(argv[2:])
        for name in ("peer", "bench_dir", "original_peer", "build_dir", "runs_dir", "env_dir", "repo"):
            if getattr(a, name):
                setattr(a, name, os.path.abspath(getattr(a, name)))
        s = run_tool.load_sweep(a.sweeps[0])
        r = runner.Runner(a, s)
        r.apply_quick()
        return r.sweep_dir, [r.rid(x) for x in r.runs()]

    def steps(self, item, lane=None):
        """[(argv, output file or None, header lines)] of the items that are a list of commands."""
        kind = item["kind"]
        d = self.data
        if kind == "build":
            return [(["bash", "-c", c], None, []) for c in item["commands"]]
        if kind == "env":
            return [(["bash", "-c", c["cmd"]], d.p("env", c["name"] + ".txt"), ["# label: " + self.label, "# $ " + c["cmd"]]) for c in item["capture"]]
        if kind == "validate":
            return [([PY, self.tool("tools/bench/validate/validate.py"), item["check"], "--runs-dir", d.p("validate", "runs"), "--out", d.p("validate")], None, [])]
        if kind == "probe":
            argv = [PY if x == "python3" else x for x in (sm.quick_command(item) if self.scale == "quick" else item["command"])]
            argv[1] = self.tool(argv[1])
            return [(argv, d.p(item["out"]), ["label: " + self.label, ""])]
        if kind == "profile":
            out = []
            for line in sm.command_lines(item, d.path, scale=self.scale):   # the quick scale: one take with the profile tool's short windows (`--smoke`, in the line)
                argv = shlex.split(line)
                argv[0] = PY
                argv[1] = self.tool(argv[1])
                if item.get("auto"):
                    argv += ["--configs", d.p("profiles", "auto.toml")]
                if self.profile == "smoke":  # the profile tool has one short form: its short windows
                    argv.append("--smoke")
                if lane:  # beside other items, in a lane that may be narrower than the job's CPU budget: the job shares the lane's CPUs and says so (F-055)
                    argv += ["--parallel", str(self.jobs)]
                out.append((argv, None, []))
            return out
        return []

    # ---------------------------------------------------------------------------------------------------------- one item
    def log_open(self, item):
        os.makedirs(self.data.item_dir(item["id"]), exist_ok=True)
        return open(self.data.p("items", item["id"], "log.txt"), "a")

    def wait(self, p):
        try:
            if self.stop is None:
                return p.wait()
            while True:  # items taken at the same time: look for the end of the suite between the waits (only the main thread gets the signal)
                try:
                    return p.wait(0.5)
                except subprocess.TimeoutExpired:
                    if self.stop.is_set():
                        raise KeyboardInterrupt
        except BaseException:
            p.terminate()
            try:
                p.wait(60)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
            raise

    def run_command(self, argv, log, out=None, header=(), timeout=None):
        log.write("$ %s%s\n" % (shlex.join(argv), (" > " + out) if out else ""))
        log.flush()
        target = None
        if out:
            os.makedirs(os.path.dirname(out), exist_ok=True)
            target = open(out, "w")
            for h in header:
                target.write(h + "\n")
            target.flush()
        if self.stop is not None and self.stop.is_set():  # the suite is being interrupted: no command is started
            raise KeyboardInterrupt
        try:
            p = subprocess.Popen(argv, cwd=ROOT, stdout=target or log, stderr=subprocess.STDOUT if target else log)
            try:
                code = p.wait(timeout) if timeout else self.wait(p)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                code = 124
                log.write("(no end after %d s: killed)\n" % timeout)
            except BaseException:
                self.wait(p)
                raise
            if target and code != 0:
                target.write("# exit %d\n" % code)
        finally:
            if target:
                target.close()
        log.write("exit %d\n" % code)
        log.flush()
        if code in INTERRUPTED_STATUS:  # Ctrl-C ends the command too (it is sent to the whole foreground group): the item is stopped, never failed, never run again here
            log.write("(interrupted)\n")
            log.flush()
            raise KeyboardInterrupt
        return code

    def folder_state(self, sweep_dir, rid):
        return store.state_of(os.path.join(sweep_dir, rid))

    def flags_of(self, sweep_dir, rid):
        try:
            with open(os.path.join(sweep_dir, rid, "bench.json")) as f:
                return json.load(f)
        except (OSError, ValueError):
            return None

    def flagged(self, bench, lane=None, aside=False):
        """The flags of a run that set it aside once: a neighbour, a dirty tree, an environment that changed, a power state that is not the
        one the preflight read. In a lane (`aside`: when deciding what to take again) a neighbour is no reason: the lane's CPUs are its own, whatever else is busy
        is the other lanes, and a retake would meet them again; the flag stays in the run, the item lists it among the runs still flagged, the report leaves the run out."""
        if not bench:
            return []
        out = [f["flag"] for f in bench.get("flags", []) if f["flag"] in SET_ASIDE_FLAGS and not (aside and lane and f["flag"] == "noisy_neighbour")]
        if self.allow_dirty:
            out = [f for f in out if f != "dirty_tree"]
        reasons = bench.get("orientation_reasons") or []
        if suite_host.power_categories(reasons) != self.details["power_categories"]:
            out.append("power_state_changed")
        return out

    def take_sweep_item(self, item, log, lane=None):
        """The invocations of a sweep or drift item, the flagged runs set aside once and taken again. (exit code, text, runs, folders, aside, flagged)."""
        argvs = self.argvs(item, lane)
        expect = [self.expected(av) for av in argvs]
        retaken = False
        aside = []
        attempts = 0
        code = 1
        while attempts < 1 + self.m.retries:
            attempts += 1
            code = self.invoke_all(argvs, log, lane)
            if code == 0 and not retaken:
                moved = []
                for sweep_dir, rids in expect:
                    for rid in rids:
                        fl = self.flagged(self.flags_of(sweep_dir, rid), lane, aside=True)
                        if fl and self.folder_state(sweep_dir, rid) == "complete":
                            dest = suite_data.move_aside(self.data.path, os.path.join(sweep_dir, rid), os.path.basename(sweep_dir), rid)
                            moved.append({"sweep": os.path.basename(sweep_dir), "run": rid, "flags": fl, "to": os.path.relpath(dest, self.data.path)})
                if moved:
                    retaken = True
                    aside += moved
                    log.write("set aside %d flagged run(s), taking them again once\n" % len(moved))
                    code = self.invoke_all(argvs, log, lane)
            if code == 0:
                break
            log.write("attempt %d: exit %d\n" % (attempts, code))
        folders, still = [], []
        for sweep_dir, rids in expect:
            for rid in rids:
                if self.folder_state(sweep_dir, rid) == "complete":
                    folders.append("%s/%s" % (os.path.basename(sweep_dir), rid))
                    fl = self.flagged(self.flags_of(sweep_dir, rid))
                    if fl:
                        still.append({"sweep": os.path.basename(sweep_dir), "run": rid, "flags": fl})
        text = "" if code == 0 else "exit %d after %d attempt%s" % (code, attempts, "" if attempts == 1 else "s")
        if code == 0 and len(folders) != sum(len(r) for _, r in expect):
            code, text = 1, "%d of %d runs are complete" % (len(folders), sum(len(r) for _, r in expect))
        return code, text, attempts, len(folders), folders, aside, still

    def invoke_all(self, argvs, log, lane=None):
        worst = 0
        for argv in argvs:
            code = self.run_command(self.pinned(argv, lane), log)
            worst = max(worst, code)
        return worst

    def take_command_item(self, item, log, lane=None):
        """Build, env, validate, probe and profile items: their commands in order; an item that exits with failure is run once more."""
        steps = [(self.pinned(argv, lane), out, header) for argv, out, header in self.steps(item, lane)]
        attempts, code, tolerated = 0, 1, []
        while attempts < 1 + self.m.retries:
            attempts += 1
            code, tolerated = 0, []
            for argv, out, header in steps:
                c = self.run_command(argv, log, out, header, CAPTURE_TIMEOUT if item["kind"] == "env" else None)
                if c != 0 and item["kind"] == "env":
                    tolerated.append(out and os.path.basename(out)[:-4] or "?")  # a capture of the host that fails is recorded in its file, not a failed item
                elif c != 0:
                    code = c
                    break
            if code == 0:
                break
            log.write("attempt %d: exit %d\n" % (attempts, code))
        text = "" if code == 0 else "exit %d after %d attempt%s" % (code, attempts, "" if attempts == 1 else "s")
        if code == 0 and tolerated:
            text = "captures with a non-zero exit (recorded in their files): " + ", ".join(tolerated)
        return code, text, attempts

    def load_seen(self, item, lane=None):
        load = hostenv.load_average()
        seen = {"load1": load[0] if load else None, "busy_share": None}
        if item["kind"] in ("sweep", "drift"):
            try:
                busy = hostenv.busy_share(lane["cpus"] if lane else hostenv.parse_cpulist(self.details["cpus"]), self.a.noise_seconds)
                seen["busy_share"] = None if busy is None else round(busy, 4)
            except (OSError, ValueError, ZeroDivisionError):
                pass  # not readable: recorded as null, the runner flags a neighbour per run
        return seen

    def record_build(self, item):
        a = self.a
        with self.data.lock:
            self._record_build(item)

    def _record_build(self, item):
        a = self.a
        build_dir = os.path.abspath(a.build_dir) if a.build_dir else os.path.join(ROOT, "build", "bench-release")
        info = suite_host.build_info(build_dir)
        peer = os.path.abspath(a.peer) if a.peer else os.path.join(build_dir, "src", "peer", "mdp_peer")
        bench = os.path.abspath(a.bench_dir) if a.bench_dir else os.path.join(build_dir, "tools", "bench")
        self.data.doc["build"].update({"compiler": info.get("compiler"), "buildtype": info.get("buildtype"), "flags": info.get("cpp_args"),
                                       "built": info["available"], "mdp_peer": peer, "bench_dir": bench,
                                       "original_peer": os.path.abspath(a.original_peer) if a.original_peer else None})
        self.data.save()

    def take(self, item, k, n, lane=None):
        ident = item["id"]
        self.data.record(ident, outcome="running", text="", attempts=0, exit=None, started=suite_data.now(), ended=None, load_seen=self.load_seen(item, lane))
        if self.jobs > 1:  # where the item ran: a lane (its CPUs) or alone (nothing else ran)
            self.data.record(ident, lane=lane["name"] if lane else "alone", cpus=lane["cpus"] if lane else None)
        if self.scale == "quick":
            self.data.record(ident, shortened=sm.quick_form(item)[0])  # quick, windows, none (no short form: run as at the full scale) or - (nothing to shorten)
        log = self.log_open(item)
        with open(self.data.p("items", ident, "command.txt"), "w") as f:
            if item["kind"] in ("sweep", "drift"):
                for av in self.argvs(item, lane):
                    f.write(shlex.join(self.pinned(av, lane)) + "\n")
            else:
                for argv, out, _ in self.steps(item, lane):
                    f.write(shlex.join(self.pinned(argv, lane)) + (" > " + out if out else "") + "\n")
        extra = {}
        try:
            if item["kind"] == "build":
                if self.no_build:
                    code, text, attempts = 0, "not built: the programs are given (--no-build)", 0
                else:
                    code, text, attempts = self.take_command_item(item, log)
                self.record_build(item)
            elif item["kind"] in ("sweep", "drift"):
                code, text, attempts, runs, folders, aside, still = self.take_sweep_item(item, log, lane)
                extra = {"runs": runs, "run_folders": folders, "aside": aside}
                if still:
                    extra["flagged"] = still
                    text = (text + "; " if text else "") + "%d run(s) still flagged after the retake (the report leaves them out)" % len(still)
                elif aside and code == 0:
                    text = "%d flagged run(s) set aside and taken again" % len(aside)
            else:
                code, text, attempts = self.take_command_item(item, log, lane)
        finally:
            log.close()
        with open(self.data.p("items", ident, "attempts.json"), "w") as f:
            json.dump({"attempts": attempts, "exit": code, "text": text}, f, indent=1)
            f.write("\n")
        outcome = sm.RAN if code == 0 else sm.FAILED
        self.data.record(ident, outcome=outcome, text=text, attempts=attempts, exit=code, ended=suite_data.now(), **extra)
        if code != 0:
            self.failed.append(ident)
            if lane:
                self.lane_failed[ident] = (lane["name"], text)
        return outcome, text

    # --------------------------------------------------------------------------------------------------------- redo
    def set_aside_item(self, item):
        d = self.data
        moved = []
        if item["kind"] in ("sweep", "drift"):
            for av in self.argvs(item):
                sweep_dir, rids = self.expected(av)
                for rid in rids:
                    p = os.path.join(sweep_dir, rid)
                    if os.path.exists(p):
                        moved.append(suite_data.move_aside(d.path, p, os.path.basename(sweep_dir), rid))
        else:
            for rel, path in suite_data.item_paths(item, d.path, scale=self.scale):
                if os.path.exists(path):
                    moved.append(suite_data.move_aside(d.path, path, "items-data", rel.replace("/", "_")))
        idir = d.p("items", item["id"])
        if os.path.exists(idir):
            moved.append(suite_data.move_aside(d.path, idir, "items", item["id"]))
        with d.lock:
            d.doc["items"].pop(item["id"], None)
            d.save()
        return moved

    # ----------------------------------------------------------------------------------------------------- auto jobs
    def decide_auto(self):
        doc = self.data.doc
        if doc["auto_items"] is not None:
            return
        if self.scale == "quick":   # one point of each sweep: nothing to choose between, and every added job would be a profile the bound of the pass does not hold
            items, notes = [], ["quick scale: the data has one point of each sweep, so the rule has nothing to select between: no `auto-` job is added"]
        else:
            items, notes = suite_select.select(self.data.p("runs"), self.m.rule, sm.profile_configs(), "unoptimized")
        with self.data.lock:
            doc["auto_items"] = items
            if items:
                os.makedirs(self.data.p("profiles"), exist_ok=True)
                with open(self.data.p("profiles", "auto.toml"), "w") as f:
                    f.write(suite_select.configs_toml(items))
            doc["auto_notes"] = notes
            self.data.save()
        self.say("profile selection (the rule of the manifest, over the data of this run):\n" + "\n".join("  " + line for line in notes))

    # --------------------------------------------------------------------------------------------------------- loop
    def sequence(self):
        return suite_data.effective_manifest(self.m, self.data.doc["auto_items"]).items

    def admit(self, item, k, n):
        """What an item needs before it is taken: a redo moves its data aside; an item that ran before, or that this host or the selection does not run, is settled here
        (recorded, one line). True when the item has to be taken."""
        ident = item["id"]
        prev = self.data.doc["items"].get(ident)
        if ident in self.redo and prev:
            self.set_aside_item(item)
            prev = None
        cls, text = self.decide(item)
        if prev and prev.get("outcome") == sm.RAN:
            self.say("[%d/%d] %-34s ran before" % (k, n, ident))
            return False
        if cls != sm.RAN:
            self.data.record(ident, outcome=cls, text=text)
            self.say("[%d/%d] %-34s %s" % (k, n, ident, text))
            return False
        return True

    def start_line(self, item, k, n, lane=None):
        what = ("runs %d" % sm.run_count(self.m, item, self.variants, smoke=self.profile == "smoke", scale=self.scale)) if item["kind"] in ("sweep", "drift") else item["kind"]
        if self.scale == "quick":
            form = sm.quick_form(item)[0]
            what += ", " + {"quick": "quick", "windows": "short windows", "none": "not shortened", "-": "nothing to shorten"}[form]
        if self.jobs > 1:
            what += "; " + ("lane %s, CPUs %s" % (lane["name"], hostenv.format_cpulist(lane["cpus"])) if lane else "alone")
        self.say("[%d/%d] %-34s start (%s)" % (k, n, item["id"], what))

    def loop(self):
        if self.jobs > 1:
            return self.loop_parallel()
        doc = self.data.doc
        seq = self.sequence()
        k = 0
        while k < len(seq):
            item = seq[k]
            if item["kind"] == "profile" and doc["auto_items"] is None:
                self.decide_auto()
                seq = self.sequence()
            k += 1
            ident = item["id"]
            if not self.admit(item, k, len(seq)):
                continue
            self.start_line(item, k, len(seq))
            outcome, text = self.take(item, k, len(seq))
            self.say("[%d/%d] %-34s %s%s" % (k, len(seq), ident, outcome, (": " + text) if text else ""))

    # ----------------------------------------------------------------------------------------------------- in parallel
    def alone_reason(self, item):
        """Why an item runs alone in this directory (suite_schedule), or None when it runs in a lane."""
        if item["id"] not in self.alone_cache:
            self.alone_cache[item["id"]] = suite_schedule.kind_reason(item, self.own_original_build)
        return self.alone_cache[item["id"]]

    def work(self, item, k, n, lane, done):
        """One item in its own thread: the lines of the loop, the item, and its end handed to the loop (an interruption or an error too)."""
        try:
            self.start_line(item, k, n, lane)
            outcome, text = self.take(item, k, n, lane)
            self.say("[%d/%d] %-34s %s%s" % (k, n, item["id"], outcome, (": " + text) if text else ""))
            done.put((item["id"], None))
        except BaseException as e:
            done.put((item["id"], e))

    def loop_parallel(self):
        """The items in lanes, as many at once as there are lanes, in manifest order wherever nothing makes one wait: an item that runs alone waits for every item before it
        and holds back every item after it; an item in a lane waits for the last alone item before it, for an earlier item of the same sweep, and (a profile job) for every
        earlier sweep. The profile selection is made when every item before the first profile job has ended (it reads their data). A failed item does not stop the others."""
        doc = self.data.doc
        done = queue.Queue()
        status = {}
        free = list(self.lanes)
        running = {}
        try:
            while True:
                seq = self.sequence()
                for k, item in enumerate(seq, 1):
                    if item["id"] not in status:
                        status[item["id"]] = "pending" if self.admit(item, k, len(seq)) else "done"
                if doc["auto_items"] is None:
                    first = next((x for x, it in enumerate(seq) if it["kind"] == "profile"), None)
                    if first is not None and all(status[it["id"]] == "done" for it in seq[:first]):
                        self.decide_auto()
                        continue
                todo = [it for it in seq if status[it["id"]] != "done"]
                if not todo:
                    break
                alone = {it["id"]: self.alone_reason(it) for it in todo}
                deps = suite_schedule.dependencies(todo, alone)
                for item in todo:
                    ident = item["id"]
                    ready = todo[0] is item if deps[ident] is None else not deps[ident]  # nothing it waits for is still to run or running
                    if status[ident] != "pending" or not ready or (not alone[ident] and not free):
                        continue
                    lane = None if alone[ident] else free.pop(0)
                    status[ident] = "running"
                    t = threading.Thread(target=self.work, args=(item, seq.index(item) + 1, len(seq), lane, done), name=ident)
                    running[ident] = (t, lane)
                    t.start()
                if not running:
                    raise RuntimeError("no item can start: %s" % [it["id"] for it in todo][:5])
                ident, err = done.get()
                t, lane = running.pop(ident)
                t.join()
                if lane:
                    free.append(lane)
                    free.sort(key=lambda x: x["name"])
                status[ident] = "done"
                if err is not None:
                    raise err
            self.retake_alone()
        except BaseException:
            self.stop.set()
            for t, _ in running.values():
                t.join()
            raise

    def retake_alone(self):
        """The quick scale asks that every item runs and leaves a valid record; the lanes share the host, so an item that failed in a lane may have failed only because of it. Each one is
        taken again, alone and with its data of the first take set aside, once the lanes are empty, in manifest order. One that runs is `ran` with the first failure kept in its record
        (`retaken_alone`: the lane and why it failed) and listed at the end of the pass; one that fails again is a failure."""
        seq = self.sequence()
        for k, item in enumerate(seq, 1):
            ident = item["id"]
            if ident not in self.lane_failed:
                continue
            lane, why = self.lane_failed.pop(ident)
            self.failed.remove(ident)
            self.set_aside_item(item)
            self.say("[%d/%d] %-34s failed in lane %s (%s): taken again alone, its first data set aside" % (k, len(seq), ident, lane, why))
            self.start_line(item, k, len(seq), None)
            outcome, text = self.take(item, k, len(seq), None)
            if outcome == sm.RAN:
                self.data.record(ident, retaken_alone=lane, first_failure=why, text=("failed in lane %s (%s), then ran alone" % (lane, why) + ("; " + text if text else "")))
            self.say("[%d/%d] %-34s %s%s" % (k, len(seq), ident, outcome, (": " + text) if text else ""))


def check_mismatch(doc, m, a, git):
    """Why a directory cannot be resumed here, or None."""
    diffs = []
    if a.scale and doc.get("scale", "full") != a.scale:
        diffs.append("scale %s, now %s (a directory is never taken at two scales)" % (doc.get("scale", "full"), a.scale))
    if doc["manifest_hash"] != m.hash:
        diffs.append("manifest %s, now %s" % (doc["manifest_hash"][:12], m.hash[:12]))
    if a.profile and doc["profile"] != a.profile:
        diffs.append("profile %s, now %s" % (doc["profile"], a.profile))
    if doc["build"]["address"] != git["address"]:
        diffs.append("tree %s, now %s" % (doc["build"]["address"][:21], git["address"][:21]))
    if a.variants is not None and csv(a.variants) != doc["variants"]:
        diffs.append("variants %s, now %s" % (doc["variants"], csv(a.variants)))
    if a.jobs is not None and a.jobs != doc.get("jobs_requested", 1):
        diffs.append("jobs %d, now %d (a directory is never taken with two numbers of jobs: its label and the flag of its runs name them)" % (doc.get("jobs_requested", 1), a.jobs))
    return "; ".join(diffs) or None


def cmd_run(a):
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    if not os.path.isdir(hostenv.sysroot()):
        print("suite: %s cannot be read: the state of the host is unknown" % hostenv.sysroot(), file=sys.stderr)
        return 2
    git = runner.git_state(a.repo or ROOT)
    if a.redo and not a.resume:
        print("suite: --redo goes with --resume DATA (it takes an item of a directory again)", file=sys.stderr)
        return 2
    if a.resume:
        data = suite_data.Data(a.resume)
        try:
            data.load()
        except suite_data.NotAData as e:
            print("suite: %s" % e, file=sys.stderr)
            return 2
        why = check_mismatch(data.doc, m, a, git)
        if why:
            print("suite: refused to resume %s: %s" % (data.path, why), file=sys.stderr)
            return 2
        a.label, a.profile, a.variants = data.doc["build_label"], data.doc["profile"], ",".join(data.doc["variants"])
        a.scale = data.doc.get("scale", "full")
        a.jobs = data.doc.get("jobs_requested", 1)
        tools, extra = data.doc["tools"], data.doc["runner_args"]
        args_from(extra, a)  # the arguments of the runner the directory was started with stand
        gone = sorted(set(c for lane in data.doc.get("lanes") or [] for c in lane) - set(os.sched_getaffinity(0)))
        if gone:
            print("suite: refused to resume %s: the CPUs of its lanes %s are not CPUs this process may use" % (data.path, hostenv.format_cpulist(gone)), file=sys.stderr)
            return 2
        data.doc["include_skipped"] = sorted(set(data.doc["include_skipped"]) | set(csv(a.include_skipped)))
        data.doc["switches"] = sorted(set(data.doc.get("switches", [])) | switches_of(a))   # a resume can turn a group on (--with-validate); it never turns one off
    else:
        defaults(a)
        choose_jobs(a, m)
        if exclusive(a) or jobs_refused(a):
            return 2
        if git["dirty"] is not False and not a.allow_dirty:
            print("suite: the tree is %s: commit first (every run of a dirty tree is flagged and left out of the report); --allow-dirty is for development"
                  % ("dirty" if git["dirty"] else "not readable as a git tree"), file=sys.stderr)
            return 2
        data = suite_data.Data(suite_data.next_dir(a.out_root, a.label, git["commit"], bool(git["dirty"]), a.profile == "smoke", a.scale, a.jobs))
        tools, extra = tools_of(a), runner_args_of(a)
    selected = [i for i in sm.select(m, csv(a.group), csv(a.item)) if a.profile != "smoke" or "smoke" in i]
    runs_dir = data.p("runs")
    state, details, info = host_state(m, selected, a, runs_dir, extra, tools, git)
    lanes, lane_cores, jobs = [], 0, 1
    if a.resume:
        lanes, lane_cores, jobs = data.doc.get("lanes") or [], data.doc.get("lane_cores", 0), data.doc.get("jobs", 1)
    elif a.jobs > 1:
        sched = schedule_for(m, a, selected, state, csv(a.include_skipped))
        if sched["refused"]:
            print("suite: " + sched["refused"], file=sys.stderr)
            return 2
        lanes, lane_cores, jobs = sched["lanes"], sched["width"], sched["n"]
        data = suite_data.Data(suite_data.next_dir(a.out_root, a.label, git["commit"], bool(git["dirty"]), a.profile == "smoke", a.scale, jobs))
    if jobs > 1:  # the runners of the lanes build nothing (two builds into one directory at the same time would collide): the programs are made before, by the item `build`
        built = any(i["kind"] == "build" and sm.item_status(m, i, state, a.profile, csv(a.variants))[0] == sm.RAN for i in selected)
        if not (a.no_build or built or (a.resume and data.doc["items"].get("build", {}).get("outcome") == sm.RAN)):
            print("suite: --jobs %d: the runners of the lanes build nothing (two builds into one directory at the same time would collide), so the programs must be built "
                  "before: include the item `build` (--item build,..), or give --no-build with the programs" % jobs, file=sys.stderr)
            return 2
    a.data_path = data.path
    label = label_for(a.profile, state, a.scale, jobs)
    text = preflight_text(m, state, details, selected, a.profile, a.scale, jobs)
    if not a.resume:
        os.makedirs(data.path, exist_ok=True)
        build = {"commit": git["commit"], "dirty": bool(git["dirty"]), "address": git["address"], "label": a.label, "reference": None}
        if a.reference:
            same = subprocess.run(["git", "-C", a.repo or ROOT, "diff", "--quiet", a.reference, "HEAD", "--", "src", "include"]).returncode == 0
            build["reference"] = {"commit": a.reference, "library_tree_same": same}
        data.new(m.hash, a.profile, csv(a.variants), label, a.label, build, {"state": state, "details": details}, extra, tools, csv(a.include_skipped), a.scale,
                 jobs, a.jobs, lanes, lane_cores, switches_of(a))
        with open(a.manifest, "rb") as src, open(data.p("manifest.toml"), "wb") as dst:
            dst.write(src.read())
    else:
        data.doc["preflight_last"] = {"state": state, "details": details}
        data.save()
    with open(data.p("preflight.txt"), "w") as f:
        f.write("label: %s\n\n%s" % (data.doc["label"], text))
    with open(data.p("preflight.json"), "w") as f:
        json.dump({"label": data.doc["label"], "state": state, "details": details}, f, indent=1)
        f.write("\n")
    print(text, end="")
    print("data directory: %s\nlabel of every number: %s\n" % (data.path, data.doc["label"]), flush=True)
    if jobs > 1:
        print("%d lanes (items taken at the same time, each pinned to CPUs of its own; the items that run alone wait for the others and hold them back):" % jobs)
        for k, cpus in enumerate(lanes):
            print("  lane %s  CPUs %s" % (suite_schedule.lane_name(k), hostenv.format_cpulist(cpus)))
        print(flush=True)
    col = Collection(a, m, data, state, details, git, data.doc["build"])
    old = signal.signal(signal.SIGTERM, on_term)
    try:
        col.loop()
    except KeyboardInterrupt:
        for ident, st in list(data.doc["items"].items()):   # every item that was taken and not ended (the threads of --jobs have ended): stopped by the interrupt, to be taken again
            if st.get("outcome") == "running":
                data.record(ident, outcome=sm.INTERRUPTED, text="interrupted: taken again by run --resume", ended=suite_data.now())
        print("\nsuite: interrupted: the state is saved; go on with: run --resume %s" % data.path)
        return 130
    finally:
        signal.signal(signal.SIGTERM, old)
    data.doc["finished"] = suite_data.now()
    data.save()
    return finish(col, m, data)


def finish(col, m, data):
    eff = suite_data.effective_manifest(m, data.doc["auto_items"])
    files = suite_data.files_for_check(eff, data.doc, data.path)
    text, _ = sm.format_check(eff, data.doc, data.doc["label"], data.path, files)
    print()
    print(text, end="")
    again = sorted(i for i, st in data.doc["items"].items() if st.get("retaken_alone"))
    if again:
        print("suite: %d item(s) failed in a lane and ran when taken again alone (recorded in suite.json as retaken_alone, the first data under aside/): %s" % (len(again), ", ".join(again)))
    if col.failed:
        print("suite: %d item(s) failed: %s" % (len(col.failed), ", ".join(col.failed)))
        return 1
    return 0


# ------------------------------------------------------------------------------------------------------------------------- check

def cmd_check(a):
    data = suite_data.Data(a.data)
    try:
        doc = data.load()
    except suite_data.NotAData as e:
        print("suite: %s" % e, file=sys.stderr)
        return 2
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    eff = suite_data.effective_manifest(m, doc.get("auto_items"))
    extra = []
    copy = data.p("manifest.toml")
    if os.path.exists(copy):
        import hashlib
        with open(copy, "rb") as f:
            if hashlib.sha256(f.read()).hexdigest() != doc["manifest_hash"]:
                extra.append("MANIFEST manifest.toml of the directory is not the manifest its state file names")
    files = suite_data.files_for_check(eff, doc, data.path)
    groups = csv(a.group)
    extra += annotation_problems(data, m, a.annotations)
    if a.complete:
        for i in (sm.select(eff, groups) if groups else eff.items):
            st = doc["items"].get(i["id"], {})
            if st.get("outcome", "").startswith("not run"):
                extra.append("INCOMPLETE %s: %s" % (i["id"], st.get("text", st["outcome"])))
    text, rc = sm.format_check(eff, doc, doc["label"], a.data, files, annotation_problems=extra, groups=groups)
    print(text, end="")
    return rc


def annotation_problems(data, m, ann_dir=None):
    """The `ANNOTATION` and `SOURCE` problems of a directory: a stale note, a number of the report with no source row (the annotations are read as the report reads them;
    the noise bound they default to is derived from the directory's takes in a scratch folder)."""
    import shutil
    b = rb.Build(data.path, m, ann_dir)
    tmp = rb.tempfile.mkdtemp(prefix="suite-check-")
    try:
        b._rep = tmp
        b.make_noise(tmp)
        b.make_notes()
        out = list(b.ann_problems)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if os.path.isdir(data.p("report")):
        out += rb.source_problems(data.p("report"))
    return out


# ------------------------------------------------------------------------------------------------------------------------ report

def cmd_report(a):
    import shutil
    data = suite_data.Data(a.data)
    try:
        data.load()
    except suite_data.NotAData as e:
        print("suite: %s" % e, file=sys.stderr)
        return 2
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    if not data.doc.get("label"):
        print("suite: %s records no label (the host state its numbers are taken in: `orientation only, profile=..., governor=...` or `results`): no number can be labelled, "
              "so there is no report; take the directory again" % data.p("suite.json"), file=sys.stderr)
        return 2
    if a.noise and not os.path.isfile(a.noise):
        print("suite: --noise %s is not a file" % a.noise, file=sys.stderr)
        return 2
    out = os.path.abspath(a.out) if a.out else data.p("report")
    b, tmp = rb.build_into(data.path, m, a.annotations, a.noise)
    try:
        if a.check:
            bad = rb.compare_report(b, out, tmp)
            for line in bad:
                print("report: %s" % line, file=sys.stderr)
            print("report: %s (%d files)" % ("differs" if bad else "ok", len(b.files)))
            return 1 if bad else 0
        rb.write_report(b, out)
        text, rc = b.check_text()
        print("report: wrote %d files under %s" % (len(b.files), out))
        print("check of the data directory: %s%s" % ("FAIL" if rc else "ok", "" if not rc else " (the report says why: report.md, section state)"))
        for kind, why in b.problems:
            print("report: %s: %s" % (kind, why), file=sys.stderr)
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def cmd_compare(a):
    return rc_.main(a.a, a.b, a.out, a.across_states, a.across_scales)


def cmd_all(a):
    """preflight, run and report in one new data directory."""
    a.data = None
    rc = cmd_preflight(a)
    if rc != 0:
        return rc
    rc = cmd_run(a)
    data = getattr(a, "data_path", None)
    if rc in (0, 1) and data:
        ra = argparse.Namespace(data=data, out=None, check=False, annotations=None, noise=None, manifest=a.manifest)
        rr = cmd_report(ra)
        return rc or rr
    return rc


def main(argv=None):
    ap = parser()
    a = ap.parse_args(argv)
    if a.cmd is None:
        ap.print_usage(sys.stderr)
        return 2
    return {"preflight": cmd_preflight, "plan": cmd_plan, "run": cmd_run, "check": cmd_check, "report": cmd_report, "compare": cmd_compare, "all": cmd_all}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
