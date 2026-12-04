#!/usr/bin/env python3
"""suite.py SUBCOMMAND ...: the benchmark suite's collection phase (`./run_benchmarks.sh` is a one-line wrapper of this).

  preflight [DATA]      read (never change) the state of the host: power, profile, governor, load, disk, programs, the build, the tree, and for
                        each item that needs a root step the runner's own read-back; print it, the label every number will carry and the root
                        commands that would turn skipped items on (given, never run). With DATA: also <DATA>/preflight.json and .txt
  plan                  the ordered items with their run counts and what each would do on this host
  run                   the collection phase: every item of tools/bench/suite.toml, one at a time, in manifest order, into a new data directory
                        runs/suite-<label>-<commit12>[-dirty|-smoke|-quick]-<n>/ (the state is <DATA>/suite.json, written after every item)
  run --resume DATA     go on in a directory: finished items are skipped, failed ones retried, `not run (environment not confirmed)` ones
                        read again; refused (exit 2) when the commit, the manifest, the profile, the scale or the variants differ from the directory's
  check DATA            every item has data or an explicit outcome: no silent gap (exit 0 ok, 1 a problem, 2 not a data directory)
  report DATA [--out DIR] [--check]
                        the processing phase: `check` first (its verdict heads the report), the noise bound, the tables and plots, the readers, the annotations;
                        writes <DATA>/report/ from the directory only; --check makes it again and compares byte for byte (exit 1 when different)
  compare A B [--out FILE] [--across-states] [--across-scales]
                        two result sets (a data directory with a report, or a committed results/ folder) point by point against the noise bound; a quick-scale set
                        is compared with a full-scale one only under --across-scales
  all                   preflight, run and report, in that order, in one new data directory (the options of run)

run options: --profile full|smoke (smoke: the items that have a `smoke` entry, the runner's --smoke override, never results), --scale full|quick
(quick: every item the full profile runs, in the same order, each shortened: the sweeps and drift guards by the runner's --quick override (3 s, 1 s warm-up, at most 3
repeats), the profile jobs by the profile tool's short windows; the validation checks and the probe have no short form and run as at the full scale; the label of
every number is `QUICK SCALE: not results; ...`, the noise bound is not derived from quick takes; exclusive with --profile smoke; plan shows it), --variants A,B,
--group G,.., --item ID,.., --label NAME (the build under test; default unoptimized), --peer/--bench-dir/--build-dir/--original-peer (the
programs, as the runner takes them), --no-build, --allow-dirty (development: every run is flagged `dirty_tree`), --redo ITEM,.. (the item's data
goes to aside/ and it is taken again), --include-skipped ITEM,.. (attempt an item a finding makes fail), --reference COMMIT (recorded).

Exit status of run: 0 no item failed (items `not run` are outcomes, listed at the end); 1 an item failed after its retries; 2 refused to start;
130 interrupted (the state is saved: --resume). The suite never runs a root command and never changes the host: it reads it and prints
what the owner would run. A failed item is run once more; a run flagged `noisy_neighbour`, `dirty_tree`, `environment_changed` or a change of the
power state while the item ran is moved to aside/ and taken again once. Nothing here reads a clock to decide anything.
"""
import argparse
import json
import os
import shlex
import signal
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import hostenv, runner, store, suite_data, suite_host, suite_manifest as sm, suite_select  # noqa: E402
from lib import suite_report_build as rb, suite_report_compare as rc_  # noqa: E402
import run as run_tool  # noqa: E402

ROOT = sm.ROOT
PY = sys.executable
SET_ASIDE_FLAGS = ("noisy_neighbour", "dirty_tree", "environment_changed")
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
    p.add_argument("--scale", choices=sm.SCALES, help="default full; quick: every item the full profile runs, each shortened (never results)")
    p.add_argument("--variants", help="A,B: only these variants of the sweeps")
    p.add_argument("--group", help="G,..: only the items of these groups")
    p.add_argument("--item", help="ID,..: only these items")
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


def exclusive(a):
    """True (and says so) when the smoke profile and the quick scale are asked for together: two different shortenings of the same runs."""
    if a.profile == "smoke" and a.scale == "quick":
        print("suite: --profile smoke and --scale quick are exclusive (the smoke profile is the nine items that have a smoke entry at the runner's smoke override; the quick scale is all the "
              "items of the full profile at its quick override)", file=sys.stderr)
        return True
    return False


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

def label_for(profile, state, scale="full"):
    base = sm.label_of(state)
    if scale == "quick":
        return sm.label_for_scale(base, scale)
    if profile != "smoke":
        return base
    return "SMOKE: not results" + ("" if base == sm.LABEL_RESULTS else "; " + base)


def host_state(m, items, a, runs_dir, extra, tools, git):
    build_dir = os.path.abspath(a.build_dir) if a.build_dir else os.path.join(ROOT, "build", "bench-release")
    info = suite_host.build_info(build_dir)
    build_text = "%s %s (%s)" % (a.label, git["commit"][:12], ("%s O%s, %s" % (info["buildtype"], info["optimization"], info["compiler"])) if info["available"] else "not built yet")
    tree = "unknown" if git["dirty"] is None else ("dirty" if git["dirty"] else "clean")
    state, details = suite_host.read_state(m, items, runs_dir, build_text, tree, tool_path(tools, "tools/bench/run.py"), extra, a.label)
    return state, details, info


def preflight_text(m, state, details, items, profile, scale="full"):
    text = sm.format_preflight(m, state, items)
    text += "\n" + suite_host.programs_text(details["programs"]) + "\n"
    for need, why in sorted(details["not_ready"].items()):
        text += "not confirmed: %s: %s\n" % (need, why)
    if profile == "smoke":
        text += "\nSMOKE: not results (the runner's smoke override shortens every run)\n"
    if scale == "quick":
        text += "\nQUICK SCALE: not results (every item of the full profile is run, each shortened: the runner's quick override for the sweeps, short windows for the profile jobs; "\
                "the validation checks and the probe have no short form and run as they do at the full scale)\n"
    return text


def cmd_preflight(a):
    defaults(a)
    if exclusive(a):
        return 2
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    if not os.path.isdir(hostenv.sysroot()):
        print("suite: %s cannot be read: the state of the host is unknown" % hostenv.sysroot(), file=sys.stderr)
        return 2
    git = runner.git_state(a.repo or ROOT)
    tools, extra = tools_of(a), runner_args_of(a)
    state, details, info = host_state(m, m.items, a, os.path.join(a.out_root, "preflight"), extra, tools, git)
    text = preflight_text(m, state, details, m.items, a.profile, a.scale)
    print(text, end="")
    if a.data:
        os.makedirs(a.data, exist_ok=True)
        with open(os.path.join(a.data, "preflight.txt"), "w") as f:
            f.write("label: %s\n\n%s" % (label_for(a.profile, state, a.scale), text))
        with open(os.path.join(a.data, "preflight.json"), "w") as f:
            json.dump({"label": label_for(a.profile, state, a.scale), "state": state, "details": details}, f, indent=1)
            f.write("\n")
    return 0


def cmd_plan(a):
    defaults(a)
    if exclusive(a):
        return 2
    m = load_manifest(a.manifest)
    if m is None:
        return 2
    if not os.path.isdir(hostenv.sysroot()):
        print("suite: %s cannot be read: the state of the host is unknown" % hostenv.sysroot(), file=sys.stderr)
        return 2
    git = runner.git_state(a.repo or ROOT)
    tools, extra = tools_of(a), runner_args_of(a)
    items = sm.select(m, csv(a.group), csv(a.item))
    state, details, info = host_state(m, items, a, os.path.join(a.out_root, "plan"), extra, tools, git)
    print(sm.format_plan(m, state, csv(a.group), csv(a.item), a.profile, csv(a.variants), a.scale), end="")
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
        self.groups, self.ids = csv(a.group), csv(a.item)
        self.redo = set(csv(getattr(a, "redo", None)))
        self.label = doc["label"]
        self.failed = []
        self.allow_dirty = bool(getattr(a, "allow_dirty", False)) or bool(doc["build"]["dirty"])  # a dirty tree was asked for: its flag is not a reason to retake

    # ---------------------------------------------------------------------------------------------------- decisions
    def decide(self, item):
        if (self.groups and item["group"] not in self.groups) or (self.ids and item["id"] not in self.ids):
            return sm.NOT_SELECTED, "not selected (selection)"
        it = {k: v for k, v in item.items() if k != "skip"} if item["id"] in self.include else item
        return sm.item_status(self.m, it, self.state, self.profile, self.variants)

    def tool(self, rel):
        return tool_path(self.tools, rel)

    # ------------------------------------------------------------------------------------------------------ commands
    def runner_argv(self, item, entry):
        only = list(entry.get("only", []))
        if self.profile == "smoke" and item.get("smoke", {}).get("only") is not None:
            only = list(item["smoke"]["only"])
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
        if self.variants:
            argv = self.restrict_variants(argv, entry)
        return argv + self.runner_args if argv else None

    def argvs(self, item):
        """The runner invocations of a sweep or drift item (an entry none of whose runs are of the variants asked for has none)."""
        return [av for av in (self.runner_argv(item, e) for e in item["runs"]) if av]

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

    def steps(self, item):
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
            argv = [PY if x == "python3" else x for x in item["command"]]
            argv[1] = self.tool(argv[1])
            return [(argv, d.p(item["out"]), ["label: " + self.label, ""])]
        if kind == "profile":
            out = []
            for line in sm.command_lines(item, d.path):
                argv = shlex.split(line)
                argv[0] = PY
                argv[1] = self.tool(argv[1])
                if item.get("auto"):
                    argv += ["--configs", d.p("profiles", "auto.toml")]
                if self.profile == "smoke" or self.scale == "quick":  # the profile tool has one short form: its short windows
                    argv.append("--smoke")
                out.append((argv, None, []))
            return out
        return []

    # ---------------------------------------------------------------------------------------------------------- one item
    def log_open(self, item):
        os.makedirs(self.data.item_dir(item["id"]), exist_ok=True)
        return open(self.data.p("items", item["id"], "log.txt"), "a")

    def wait(self, p):
        try:
            return p.wait()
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
        return code

    def folder_state(self, sweep_dir, rid):
        return store.state_of(os.path.join(sweep_dir, rid))

    def flags_of(self, sweep_dir, rid):
        try:
            with open(os.path.join(sweep_dir, rid, "bench.json")) as f:
                return json.load(f)
        except (OSError, ValueError):
            return None

    def flagged(self, bench):
        """The flags of a run that set it aside once: a neighbour, a dirty tree, an environment that changed, a power state that is not the
        one the preflight read."""
        if not bench:
            return []
        out = [f["flag"] for f in bench.get("flags", []) if f["flag"] in SET_ASIDE_FLAGS]
        if self.allow_dirty:
            out = [f for f in out if f != "dirty_tree"]
        reasons = bench.get("orientation_reasons") or []
        if suite_host.power_categories(reasons) != self.details["power_categories"]:
            out.append("power_state_changed")
        return out

    def take_sweep_item(self, item, log):
        """The invocations of a sweep or drift item, the flagged runs set aside once and taken again. (exit code, text, runs, folders, aside, flagged)."""
        argvs = self.argvs(item)
        expect = [self.expected(av) for av in argvs]
        retaken = False
        aside = []
        attempts = 0
        code = 1
        while attempts < 1 + self.m.retries:
            attempts += 1
            code = self.invoke_all(argvs, log)
            if code == 0 and not retaken:
                moved = []
                for sweep_dir, rids in expect:
                    for rid in rids:
                        fl = self.flagged(self.flags_of(sweep_dir, rid))
                        if fl and self.folder_state(sweep_dir, rid) == "complete":
                            dest = suite_data.move_aside(self.data.path, os.path.join(sweep_dir, rid), os.path.basename(sweep_dir), rid)
                            moved.append({"sweep": os.path.basename(sweep_dir), "run": rid, "flags": fl, "to": os.path.relpath(dest, self.data.path)})
                if moved:
                    retaken = True
                    aside += moved
                    log.write("set aside %d flagged run(s), taking them again once\n" % len(moved))
                    code = self.invoke_all(argvs, log)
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

    def invoke_all(self, argvs, log):
        worst = 0
        for argv in argvs:
            code = self.run_command(argv, log)
            if code == 130:
                raise KeyboardInterrupt
            worst = max(worst, code)
        return worst

    def take_command_item(self, item, log):
        """Build, env, validate, probe and profile items: their commands in order; an item that exits with failure is run once more."""
        steps = self.steps(item)
        attempts, code, tolerated = 0, 1, []
        while attempts < 1 + self.m.retries:
            attempts += 1
            code, tolerated = 0, []
            for argv, out, header in steps:
                c = self.run_command(argv, log, out, header, CAPTURE_TIMEOUT if item["kind"] == "env" else None)
                if c == 130:
                    raise KeyboardInterrupt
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

    def load_seen(self, item):
        load = hostenv.load_average()
        seen = {"load1": load[0] if load else None, "busy_share": None}
        if item["kind"] in ("sweep", "drift"):
            try:
                busy = hostenv.busy_share(hostenv.parse_cpulist(self.details["cpus"]), self.a.noise_seconds)
                seen["busy_share"] = None if busy is None else round(busy, 4)
            except (OSError, ValueError, ZeroDivisionError):
                pass  # not readable: recorded as null, the runner flags a neighbour per run
        return seen

    def record_build(self, item):
        a = self.a
        build_dir = os.path.abspath(a.build_dir) if a.build_dir else os.path.join(ROOT, "build", "bench-release")
        info = suite_host.build_info(build_dir)
        peer = os.path.abspath(a.peer) if a.peer else os.path.join(build_dir, "src", "peer", "mdp_peer")
        bench = os.path.abspath(a.bench_dir) if a.bench_dir else os.path.join(build_dir, "tools", "bench")
        self.data.doc["build"].update({"compiler": info.get("compiler"), "buildtype": info.get("buildtype"), "flags": info.get("cpp_args"),
                                       "built": info["available"], "mdp_peer": peer, "bench_dir": bench,
                                       "original_peer": os.path.abspath(a.original_peer) if a.original_peer else None})
        self.data.save()

    def take(self, item, k, n):
        ident = item["id"]
        self.data.record(ident, outcome="running", text="", attempts=0, exit=None, started=suite_data.now(), ended=None, load_seen=self.load_seen(item))
        if self.scale == "quick":
            self.data.record(ident, shortened=sm.quick_form(item)[0])  # quick, windows, none (no short form: run as at the full scale) or - (nothing to shorten)
        log = self.log_open(item)
        with open(self.data.p("items", ident, "command.txt"), "w") as f:
            if item["kind"] in ("sweep", "drift"):
                for av in self.argvs(item):
                    f.write(shlex.join(av) + "\n")
            else:
                for argv, out, _ in self.steps(item):
                    f.write(shlex.join(argv) + (" > " + out if out else "") + "\n")
        extra = {}
        try:
            if item["kind"] == "build":
                if self.no_build:
                    code, text, attempts = 0, "not built: the programs are given (--no-build)", 0
                else:
                    code, text, attempts = self.take_command_item(item, log)
                self.record_build(item)
            elif item["kind"] in ("sweep", "drift"):
                code, text, attempts, runs, folders, aside, still = self.take_sweep_item(item, log)
                extra = {"runs": runs, "run_folders": folders, "aside": aside}
                if still:
                    extra["flagged"] = still
                    text = (text + "; " if text else "") + "%d run(s) still flagged after the retake (the report leaves them out)" % len(still)
                elif aside and code == 0:
                    text = "%d flagged run(s) set aside and taken again" % len(aside)
            else:
                code, text, attempts = self.take_command_item(item, log)
        finally:
            log.close()
        with open(self.data.p("items", ident, "attempts.json"), "w") as f:
            json.dump({"attempts": attempts, "exit": code, "text": text}, f, indent=1)
            f.write("\n")
        outcome = sm.RAN if code == 0 else sm.FAILED
        self.data.record(ident, outcome=outcome, text=text, attempts=attempts, exit=code, ended=suite_data.now(), **extra)
        if code != 0:
            self.failed.append(ident)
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
            for rel, path in suite_data.item_paths(item, d.path):
                if os.path.exists(path):
                    moved.append(suite_data.move_aside(d.path, path, "items-data", rel.replace("/", "_")))
        idir = d.p("items", item["id"])
        if os.path.exists(idir):
            moved.append(suite_data.move_aside(d.path, idir, "items", item["id"]))
        d.doc["items"].pop(item["id"], None)
        d.save()
        return moved

    # ----------------------------------------------------------------------------------------------------- auto jobs
    def decide_auto(self):
        doc = self.data.doc
        if doc["auto_items"] is not None:
            return
        items, notes = suite_select.select(self.data.p("runs"), self.m.rule, sm.profile_configs(), "unoptimized")
        doc["auto_items"] = items
        if items:
            os.makedirs(self.data.p("profiles"), exist_ok=True)
            with open(self.data.p("profiles", "auto.toml"), "w") as f:
                f.write(suite_select.configs_toml(items))
        doc["auto_notes"] = notes
        self.data.save()
        print("profile selection (the rule of the manifest, over the data of this run):")
        for line in notes:
            print("  " + line)

    # --------------------------------------------------------------------------------------------------------- loop
    def sequence(self):
        return suite_data.effective_manifest(self.m, self.data.doc["auto_items"]).items

    def loop(self):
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
            prev = doc["items"].get(ident)
            if ident in self.redo and prev:
                self.set_aside_item(item)
                prev = None
            cls, text = self.decide(item)
            if prev and prev.get("outcome") == sm.RAN:
                print("[%d/%d] %-34s ran before" % (k, len(seq), ident))
                continue
            if cls != sm.RAN:
                self.data.record(ident, outcome=cls, text=text)
                print("[%d/%d] %-34s %s" % (k, len(seq), ident, text))
                continue
            what = ("runs %d" % sm.run_count(self.m, item, self.variants, smoke=self.profile == "smoke", scale=self.scale)) if item["kind"] in ("sweep", "drift") else item["kind"]
            if self.scale == "quick":
                form = sm.quick_form(item)[0]
                what += ", " + {"quick": "quick", "windows": "short windows", "none": "not shortened", "-": "nothing to shorten"}[form]
            print("[%d/%d] %-34s start (%s)" % (k, len(seq), ident, what), flush=True)
            outcome, text = self.take(item, k, len(seq))
            print("[%d/%d] %-34s %s%s" % (k, len(seq), ident, outcome, (": " + text) if text else ""), flush=True)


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
        tools, extra = data.doc["tools"], data.doc["runner_args"]
        args_from(extra, a)  # the arguments of the runner the directory was started with stand
        data.doc["include_skipped"] = sorted(set(data.doc["include_skipped"]) | set(csv(a.include_skipped)))
    else:
        defaults(a)
        if exclusive(a):
            return 2
        if git["dirty"] is not False and not a.allow_dirty:
            print("suite: the tree is %s: commit first (every run of a dirty tree is flagged and left out of the report); --allow-dirty is for development"
                  % ("dirty" if git["dirty"] else "not readable as a git tree"), file=sys.stderr)
            return 2
        data = suite_data.Data(suite_data.next_dir(a.out_root, a.label, git["commit"], bool(git["dirty"]), a.profile == "smoke", a.scale))
        tools, extra = tools_of(a), runner_args_of(a)
    a.data_path = data.path
    selected = [i for i in sm.select(m, csv(a.group), csv(a.item)) if a.profile != "smoke" or "smoke" in i]
    runs_dir = data.p("runs")
    state, details, info = host_state(m, selected, a, runs_dir, extra, tools, git)
    label = label_for(a.profile, state, a.scale)
    text = preflight_text(m, state, details, selected, a.profile, a.scale)
    if not a.resume:
        os.makedirs(data.path, exist_ok=True)
        build = {"commit": git["commit"], "dirty": bool(git["dirty"]), "address": git["address"], "label": a.label, "reference": None}
        if a.reference:
            same = subprocess.run(["git", "-C", a.repo or ROOT, "diff", "--quiet", a.reference, "HEAD", "--", "src", "include"]).returncode == 0
            build["reference"] = {"commit": a.reference, "library_tree_same": same}
        data.new(m.hash, a.profile, csv(a.variants), label, a.label, build, {"state": state, "details": details}, extra, tools, csv(a.include_skipped), a.scale)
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
    col = Collection(a, m, data, state, details, git, data.doc["build"])
    old = signal.signal(signal.SIGTERM, on_term)
    try:
        col.loop()
    except KeyboardInterrupt:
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
