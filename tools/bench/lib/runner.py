"""The sweep runner: for every run of a sweep, refuse or run it, and write runs/<sweep>/<run-id>/.

Per run: static refusals (the sweep is out, physical hosts, drivers that need the owner's environment), the CPU set, the
`check` commands of tools/env (a run whose check does not hold, or cannot be read, is refused), the power state (orientation
only unless on mains power in the performance profile with the performance governor; the runner never changes it), the
build, the load of the CPUs; then the processes (execute.py), the record, the flags and the eligibility. The run folder:

    status.json   state (running, complete, incomplete, failed, refused) and the reason
    bench.json    what the runner knew about the run (the `bench` section of the record)
    commands.txt  every process's full command line (pinning included)
    plan.json     the plan of tools/bench/plan.py this run was made from
    run.json, series.csv   the run record (docs/run-record.md), validated; the peers' own files and logs next to them
"""
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.dirname(HERE)
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
for _p in (BENCH, os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "collect")):
    if _p not in sys.path:
        sys.path.insert(0, _p)
import fingerprint  # noqa: E402
import plan as planner  # noqa: E402
import run_record  # noqa: E402
import sweep as sw  # noqa: E402
import validate_run  # noqa: E402
from lib import execute, hostenv, procs, spread, store  # noqa: E402
from lib.execute import RunError, Refused  # noqa: E402

BANNER = "*" * 100
QUICK = {"duration_s": 1.0, "warmup_s": 0.5, "repeats": 1}  # the suite's quick scale and `run.py --quick`: the shortest window that still gives a valid run record; never a result
SMOKE = {"duration_s": 1.0, "warmup_s": 0.5, "repeats": 1}  # the tests and the suite's smoke profile: never a result
SECTIONS = {"process": lambda d: d.get("process"), "kernel": lambda d: d.get("kernel", {}).get("udp"), "derived": lambda d: d.get("derived"),
            "ss": lambda d: d.get("sockets", {}).get("ss"), "perf": lambda d: d.get("perf"), "stability": lambda d: d.get("stability"),
            "allocations": lambda d: d.get("allocations")}
NOT_APPLICABLE = {"tcp_framed": ("ss",), "iperf_tcp": ("ss",)}  # the `ss` collector lists UDP sockets: a TCP baseline has none and is not flagged for it
NOISE_LIMIT = 0.20  # busy share of the run's CPUs before the start above which a neighbour is flagged


class Interrupted(Exception):
    pass


def git_state(repo):
    def git(*a):
        r = subprocess.run(["git"] + list(a), cwd=repo, capture_output=True, text=True)
        return r.stdout if r.returncode == 0 else None
    head = git("rev-parse", "HEAD")
    if head is None:
        return {"commit": "unknown", "dirty": None, "address": "unknown"}
    status = git("status", "--porcelain", "--untracked-files=no") or ""
    dirty = bool(status.strip())
    address = head.strip()
    if dirty:
        import hashlib
        address += "+dirty-" + hashlib.sha256((git("diff", "HEAD") or "").encode()).hexdigest()[:8]
    return {"commit": head.strip(), "dirty": dirty, "address": address}


def parse_only(items):
    out = {}
    for item in items or []:
        key, _, vals = item.partition("=")
        if key not in ("variant", "value", "repeat") or not vals:
            raise SystemExit("run.py: --only takes variant=A,B  value=V,W  repeat=N,M (got %r)" % item)
        out.setdefault(key, set()).update(v for v in vals.split(","))
    return out


def value_matches(token, value):
    """A `--only value=` token names a value as the sweep file wrote it (`500ms`, `4KiB`) or as a number; a value of two numbers (`burst_loss`: percent
    and length) as `P:L`, as the plan writes it for the shim."""
    if isinstance(value, str):
        return token == value
    if isinstance(value, (list, tuple)):
        parts = token.split(":")
        return len(parts) == len(value) and all(value_matches(t, v) for t, v in zip(parts, value))
    for parse in (float, sw.parse_seconds, sw.parse_bytes, sw.parse_percent):
        try:
            if abs(parse(token) - value) < 1e-9 * max(1.0, abs(value)):
                return True
        except (ValueError, TypeError):
            continue
    return False


def selected(run, only):
    value = list(run["vary"].values())[0]
    if "variant" in only and run["variant"] not in only["variant"]:
        return False
    if "repeat" in only and str(run["repeat"]) not in only["repeat"]:
        return False
    if "value" in only and not any(value_matches(t, value) for t in only["value"]):
        return False
    return True


def original_dropped_lines(run):
    """The lines of the original's output that are not kept: a zero line at the start, a partial interval, the warm-up (it prints one line per second)."""
    return max(2, int(run["warmup_s"]) + 1)


def original_kill_at(run):
    """Seconds after the start at which the original (it never stops by itself) is killed: the run's duration, and no less than it takes to print one line past the dropped
    ones (a line at the start and one at each full second, so `dropped + 1` seconds; a quick window of 1 s ends the original with two lines, none kept: F-054)."""
    return max(run["duration_s"], original_dropped_lines(run) + 1.0)


class Runner:
    def __init__(self, args, sweep):
        self.a = args
        self.sweep = sweep
        self.runs_dir = os.path.abspath(args.runs_dir)
        self.env_dir = args.env_dir
        self.repo = args.repo or ROOT
        self.peer = args.peer
        self.bench_dir = args.bench_dir
        self.original_peer = args.original_peer
        self.build_dir = args.build_dir
        self.no_record = args.no_record
        self.no_build = args.no_build or bool(args.peer)
        self.relax = not args.require_performance
        self.noise_limit = args.noise_limit
        self.grace = args.grace
        self.allowed = set(os.sched_getaffinity(0))
        self.quick = None
        self.built = {}
        self.sweep_dir = os.path.join(self.runs_dir, sweep.name)
        self.git = git_state(self.repo)
        self.cpu_text = ""
        self.counts = {}
        self.orientation_seen = set()

    # ------------------------------------------------------------------------------------------------------- plan
    def apply_quick(self):
        if not (self.a.quick or self.a.smoke):
            return
        s = self.sweep
        base = SMOKE if self.a.smoke else QUICK
        self.quick = dict(base, repeats=min(base["repeats"], s.repeats))
        s.duration_s, s.warmup_s, s.repeats = self.quick["duration_s"], self.quick["warmup_s"], self.quick["repeats"]

    def runs(self):
        only = parse_only(self.a.only)
        out = []
        for run in planner.expand(self.sweep):
            if selected(run, only):
                run["_grace"] = self.grace
                if run["cpu_budget"] == "unrestricted":
                    # every CPU the runner may use, pinned as any other budget; the record holds a count (docs/run-record.md)
                    run["cpu_budget"] = len(self.allowed)
                out.append(run)
        return out

    def quick_key(self):
        """What the run id holds of the override: the smoke profile and the quick scale have the same windows and are two kinds of run."""
        return dict(self.quick, smoke=True) if self.quick and self.a.smoke else self.quick

    def rid(self, run):
        return store.run_id(run, self.git["address"], self.quick_key(), self.a.tag)

    # ------------------------------------------------------------------------------------------------------ builds
    def build(self, run):
        """Builds what the run's variant needs (once per variant and build type); Refused when it cannot."""
        key = (run["variant"] if run["variant"] != "udp_raw" else "udp_mmsg", run["params"]["buildtype"])
        if self.no_build or key in self.built or run["variant"].startswith("iperf") or not run["build"]:
            return
        os.makedirs(self.sweep_dir, exist_ok=True)
        log = os.path.join(self.sweep_dir, "build.log")
        env = dict(os.environ, BUILDTYPE=run["params"]["buildtype"])
        steps = []
        if run["variant"] in ("tcp_framed", "udp_mmsg", "udp_raw"):
            steps.append(["tools/bench_build.sh"])  # configures the build directory
        steps.append(run["build"])
        for argv in steps:
            r = subprocess.run(argv, cwd=ROOT, env=env, capture_output=True, text=True)
            with open(log, "a") as f:
                f.write("$ %s\n%s%s" % (" ".join(argv), r.stdout, r.stderr))
            if r.returncode != 0:
                raise Refused("build failed: %s (see %s)" % (" ".join(argv), log))
            if run["variant"] == "original" and argv == run["build"]:
                self.original_peer = self.original_peer or r.stdout.strip().splitlines()[-1]
        self.built[key] = True

    def build_original(self, buildtype):
        raise Refused("the original is not built: run tools/build_original.sh (BUILDTYPE=%s) or give --original-peer" % buildtype)

    # --------------------------------------------------------------------------------------------------- preflight
    def static_refusal(self, run):
        env = run["environment"]
        if run["status"] == "out":
            raise Refused("the sweep is out: %s" % self.sweep.reason)
        if env["kind"] == "physical":
            raise Refused("physical environment: the hosts are the owner's (O-005); the runner starts no process on another host")
        for d in run["drivers"]:
            if d["kind"] == "heterogeneous":
                raise Refused("heterogeneous recipe %r needs one network path per peer, and tools/env builds one pair of namespaces: "
                              "needs owner environment (O-067)" % d["recipe"])

    def readback(self, run):
        """Everything the runner reads before it starts a run (refusals, CPU set, the environment's `check` commands, root for namespaces,
        the power state under --require-performance); Refused with the reason, else what it read. Starts nothing and builds nothing."""
        self.static_refusal(run)
        n = run["cpu_budget"]
        if self.a.cpus:
            cpus = hostenv.parse_cpulist(self.a.cpus)
            notes, runner_cpu = ["the CPU list was given (--cpus)"], None
            if len(cpus) != n:
                raise Refused("--cpus lists %d CPUs, the CPU budget of this run is %d" % (len(cpus), n))
        else:
            cpus, notes, runner_cpu = hostenv.choose_cpus(n, self.allowed, overcommit=getattr(self.a, "parallel", 1) > 1)
            if cpus is None:
                raise Refused(notes[0])
        self.cpu_text = hostenv.format_cpulist(cpus)
        checks, refusal = hostenv.check_environment(run, cpus, self.relax, self.env_dir)
        if refusal:
            raise Refused(refusal)
        if run["environment"]["kind"] == "netns" and os.geteuid() != 0 and not os.environ.get("MDP_BENCH_ASSUME_ROOT"):
            raise Refused("needs owner environment (O-067): the processes run inside the namespaces (ip netns exec), which needs root; "
                          "run the runner as root after the owner has brought the environment up (tools/env/README.md)")
        power = hostenv.power_state(cpus)
        if not self.relax and power["orientation_only"]:
            raise Refused("power state is not the measurement state (--require-performance): " + "; ".join(power["reasons"]))
        return {"cpus": cpus, "notes": notes, "runner_cpu": runner_cpu, "checks": checks, "power": power}

    def preflight(self, run):
        pre = self.readback(run)
        self.build(run)
        return pre

    # --------------------------------------------------------------------------------------------------- one run
    def process_run(self, run, index, total):
        rid = self.rid(run)
        rdir = store.run_dir(self.runs_dir, self.sweep.name, rid)
        tag = "[%d/%d] %s" % (index, total, rid)
        state = store.state_of(rdir)
        if state == "complete" and not self.a.force:
            print("%s: skipped, already complete" % tag)
            return "skipped"
        if state == "incomplete":
            store.mark_stale(rdir)
        try:
            pre = self.preflight(run)
        except Refused as r:
            store.clear(rdir)
            store.write_status(rdir, "refused", str(r))
            print("%s: REFUSED: %s" % (tag, r))
            return "refused"
        if pre["runner_cpu"] is not None:
            os.sched_setaffinity(0, {pre["runner_cpu"]})
        store.clear(rdir)
        store.write_status(rdir, "running")
        if pre["power"]["orientation_only"]:
            self.orientation_seen.add("; ".join(pre["power"]["reasons"]))
        try:
            bench = self.execute(run, rid, rdir, pre)
        except RunError as e:
            procs.kill_all()
            store.write_status(rdir, "failed", str(e))
            print("%s: FAILED: %s" % (tag, e))
            return "failed"
        except Refused as r:
            procs.kill_all()
            store.write_status(rdir, "refused", str(r))
            print("%s: REFUSED: %s" % (tag, r))
            return "refused"
        except BaseException as e:
            procs.kill_all()
            store.write_status(rdir, "incomplete", "interrupted: %s" % (e if isinstance(e, Interrupted) else type(e).__name__))
            raise
        finally:
            procs.kill_all()
        store.write_status(rdir, "complete")
        flags = bench["flags"]
        print("%s: complete%s; %s; %s%s" % (tag, " (ORIENTATION ONLY)" if bench["orientation_only"] else "", self.result_line(rdir, run),
                                            "eligible" if bench["eligible"] else "NOT ELIGIBLE", ("; flags: " + ", ".join(f["flag"] for f in flags)) if flags else ""))
        return "complete"

    def result_line(self, rdir, run):
        try:
            with open(os.path.join(rdir, "run.json")) as f:
                rec = json.load(f)
        except OSError:
            try:
                with open(os.path.join(rdir, "result.json")) as f:
                    r = json.load(f)
                return "original: sender %.0f pkt/s, receiver %.0f pkt/s (unreliable data, not verified)" % (r["sender_tx_pps"], r["receiver_rx_pps"])
            except OSError:
                return "no record (--no-record)"
        r = spread.rate_of(rec)
        return ("%.1f msg/s" % r) if r else "no rate"

    # ------------------------------------------------------------------------------------------------------ calibrate
    def calibrate(self, run):
        p = dict(run["params"])
        p["offered_load"] = "max"
        if isinstance(p.get("burst_loss"), list):
            p["burst_loss"] = tuple(p["burst_loss"])
        value = list(run["vary"].values())[0]
        key = store.run_id(dict(run, repeat=1, vary={list(run["vary"])[0]: value}), self.git["address"], self.quick_key(), self.a.tag)
        cdir = os.path.join(self.sweep_dir, "_calibration", key)
        cfile = os.path.join(cdir, "calibration.json")
        if os.path.exists(cfile):
            with open(cfile) as f:
                return json.load(f)["reference_messages_per_s"]
        store.clear(cdir)
        procs_plan = planner.processes(self.sweep, p, run["variant"], 1)
        ex = execute.Execution(self, run, procs_plan, cdir, collectors=False)
        try:
            ex.start_all()
            ex.watch(execute.run_limit(run))
            ex.finish()
            ref = execute.reference_of(ex, run, cdir)
        finally:
            procs.kill_all()
        with open(cfile, "w") as f:
            json.dump({"reference_messages_per_s": ref, "how": "closed-loop run of the same point and variant (offered_load max), the mean rate of the load sources",
                       "commit": self.git["commit"]}, f, indent=1)
        return ref

    # ---------------------------------------------------------------------------------------------------- execute
    def execute(self, run, rid, rdir, pre):
        sweep = self.sweep
        with open(os.path.join(rdir, "plan.json"), "w") as f:
            json.dump({k: v for k, v in run.items() if not k.startswith("_")}, f, indent=1)
        load = hostenv.load_average()
        busy = hostenv.busy_share(pre["cpus"], self.a.noise_seconds)
        ref = None
        if any(d["kind"] == "calibrate" for d in run["drivers"]):
            ref = self.calibrate(run)
        drivers = [d for d in run["drivers"] if d["kind"] != "calibrate"]
        run_for_exec = dict(run, drivers=drivers)
        ex = execute.Execution(self, run_for_exec, run["processes"], rdir, ref=ref, drivers=drivers)
        extra_flags = []
        record = None
        try:
            if run["variant"].startswith("iperf"):
                record = self.exec_iperf(run, rdir, ex)
            else:
                ex.start_all()
                with open(os.path.join(rdir, "commands.txt"), "w") as f:
                    for c in ex.children.values():
                        f.write(" ".join(c.pre + c.argv) + "\n")
                ex.watch(execute.run_limit(run_for_exec), kill_at=original_kill_at(run) if run["variant"] == "original" else None)
                if run["variant"] == "original":
                    self.finish_original(run, rdir, ex)
                else:
                    ex.finish()
                    if not self.no_record:
                        record = self.build_record(run, rdir, ex)
        finally:
            procs.kill_all()
        after, _ = hostenv.check_environment(run, pre["cpus"], self.relax, self.env_dir)[0:2]
        placement = ex.placement
        bench = self.bench_section(run, rid, pre, load, busy, ref, ex, record, [r for r in after if r["status"] != "held"], placement)
        with open(os.path.join(rdir, "bench.json"), "w") as f:
            json.dump(bench, f, indent=1)
            f.write("\n")
        if record is not None:
            record["bench"] = bench
            path = os.path.join(rdir, "run.json")
            with open(path, "w") as f:
                json.dump(record, f, indent=1)
                f.write("\n")
            errors = validate_run.validate(path)
            if errors:
                raise RunError("the run record does not validate: " + "; ".join(errors[:3]))
        return bench

    def exec_iperf(self, run, rdir, ex):
        ex.values["ep"] = execute.Endpoints([], False)
        ex.start(0)
        ex.t0 = time.monotonic()
        ex.watch(execute.run_limit(run))
        c = ex.children[run["processes"][0]["name"]]
        code = c.wait(60)
        if code == 3:
            raise Refused("iperf2 is unavailable: %s" % "".join(c.lines[-1:]).strip())
        if code not in (0, 1):
            raise RunError("iperf.py exited with status %s: %s" % (code, "".join(c.lines[-3:]).strip()))
        ex.exit_codes["iperf"] = code
        with open(os.path.join(rdir, "commands.txt"), "w") as f:
            f.write(" ".join(c.pre + c.argv) + "\n")
        with open(os.path.join(rdir, "run.json")) as f:
            return json.load(f)

    def finish_original(self, run, rdir, ex):
        res = {"tool": "original", "note": "unreliable data, packets per second only, not verified: the original has no summary or verdicts"}
        drop = original_dropped_lines(run)
        for name, key, label in (("req", "send", "sender_tx_pps"), ("resp", "rcvd", "receiver_rx_pps"), ("resp", "data", "receiver_data_pps")):
            vals = []
            try:
                with open(os.path.join(rdir, name + ".log")) as f:
                    for line in f:
                        if line.startswith("send:"):
                            m = re.search(key + r": ([\d.]+)M pps", line)
                            if m:
                                vals.append(float(m.group(1)) * 1e6)
            except OSError:
                pass
            kept = vals[drop:] or []
            if not kept:
                raise RunError("the original printed no rate line for %s after the first %d" % (label, drop))
            res[label] = sum(kept) / len(kept)
            res[label + "_lines"] = len(kept)
        with open(os.path.join(rdir, "result.json"), "w") as f:
            json.dump(res, f, indent=1)

    def build_record(self, run, rdir, ex):
        import csv
        peers = []
        for name, c in ex.children.items():
            if not c.has_output:
                continue
            base = c.argv[c.argv.index("--json") + 1]
            csv_path = c.argv[c.argv.index("--csv") + 1]
            ver = c.argv[c.argv.index("--verdicts") + 1]
            with open(base) as f:
                summary = json.load(f)
            with open(csv_path) as f:
                rows = list(csv.DictReader(f))
            doc = c.attached.finish(summary, rows, ex.host)
            peers.append({"name": name, "json": base, "csv": csv_path, "verdicts": ver, "collectors": doc})
        bd = execute.build_dir_of(self, run["params"]["buildtype"])
        fp = fingerprint.fingerprint(bd if os.path.isdir(bd) else None, repo=self.repo)
        try:
            record, series = run_record.build(peers, fp, ex.values["bin"]["mdp_peer"])
        except run_record.RunRecordError as e:
            raise RunError("the run record cannot be built: %s" % e)
        run_record.write(rdir, record, series)
        return record

    # ------------------------------------------------------------------------------------------------ the section
    def flags_of(self, run, pre, busy, ex, record, changed, placement):
        flags = []

        def add(flag, category, detail):
            flags.append({"flag": flag, "category": category, "detail": detail})
        if record is not None:
            failed = record["verdicts"]["failed"]
            if failed:
                add("verdict_failed", "verdicts", ", ".join(failed))
            wanted = [c for c in (run["collectors"] or []) if c not in NOT_APPLICABLE.get(run["variant"], ())]
            for peer in record["peers"]:
                doc = peer["collectors"]
                if doc.get("available") is False:
                    add("collector_missing", "collectors", "%s: no collectors (%s)" % (peer["name"], doc.get("reason")))
                    continue
                for sec in wanted:
                    fig = SECTIONS[sec](doc)
                    if not isinstance(fig, dict) or fig.get("available") is False:
                        add("collector_missing", "collectors", "%s: %s unavailable (%s)" % (
                            peer["name"], sec, fig.get("reason", "not collected") if isinstance(fig, dict) else "not collected"))
            fp = record["fingerprint"]
            g = fp["git"]
            if g.get("available") is False or g.get("dirty") is None:
                add("git_state_unknown", "clean_tree", "the state of the tree could not be read")
            elif g["dirty"]:
                add("dirty_tree", "clean_tree", "tracked files differ from commit %s" % g["commit"][:12])
            b = fp["build"]
            if b.get("available") is False:
                add("build_unknown", "environment", "the build is not described (%s)" % b.get("reason"))
            else:
                o = b["options"]
                if o.get("buildtype") != "release":
                    add("build_not_release", "environment", "build type is %s" % o.get("buildtype"))
                if execute.sanitized(o.get("b_sanitize")):
                    add("build_sanitizer", "environment", "built with sanitizer %s" % o["b_sanitize"])
        else:
            if run["variant"] == "original":
                add("no_verdicts", "verdicts", "the original has no summary or verdicts: packets per second only")
                add("collector_missing", "collectors", "no collectors are attached to the original")
            g = git_state(self.repo)
            if g["dirty"]:
                add("dirty_tree", "clean_tree", "tracked files differ from commit %s" % g["commit"][:12])
        if pre["power"]["orientation_only"]:
            add("power_state", "governor", "; ".join(pre["power"]["reasons"]))
        if busy is not None and busy > self.noise_limit:
            add("noisy_neighbour", "environment", "other work used %.0f%% of the run's CPUs before the start (limit %.0f%%)" % (100 * busy, 100 * self.noise_limit))
        if changed:
            add("environment_changed", "environment", "%s: %s after the run" % (changed[0]["command"], changed[0]["status"]))
        bad = {n: v for n, v in placement.items() if v is not None and hostenv.parse_cpulist(v) != pre["cpus"]}
        if bad:
            add("placement", "environment", "Cpus_allowed_list differs from %s: %s" % (self.cpu_text, bad))
        if self.quick and self.a.smoke:
            add("smoke_override", "smoke", "shortened by --smoke: never a result")
        elif self.quick:
            add("quick_override", "environment", "shortened by --quick: never a result")
        over = [x for x in pre["notes"] if x.startswith("overcommitted")]
        if over:
            add("cpu_overcommit", "environment", over[0] + " (quick scale in a lane, never a result)")
        if getattr(self.a, "parallel", 1) > 1:
            add("parallel_override", "environment", "taken beside %d other items of the suite, each on CPUs of its own (--parallel %d): never a result" % (self.a.parallel - 1, self.a.parallel))
        return flags

    def bench_section(self, run, rid, pre, load, busy, ref, ex, record, changed, placement):
        flags = self.flags_of(run, pre, busy, ex, record, changed, placement)
        required = set(run["eligibility"] or [])
        value = list(run["vary"].values())[0]
        b = {
            "run_id": rid, "sweep": run["sweep"], "class": run["class"], "variant": run["variant"], "parameter": list(run["vary"])[0],
            "value": value, "repeat": run["repeat"], "seed": run["seed"], "labels": run["labels"],
            "duration_s": run["duration_s"], "warmup_s": run["warmup_s"], "quick": self.quick,
            "cpu_budget": run["cpu_budget"], "cpus": self.cpu_text, "placement": {k: v or "unreadable" for k, v in placement.items()},
            "orientation_only": pre["power"]["orientation_only"], "orientation_reasons": pre["power"]["reasons"],
            "flags": flags, "eligible": not any(f["category"] in required or f["category"] == "smoke" for f in flags),
            "environment_checks": [{"command": c["command"], "status": c["status"], "exit_code": c["exit_code"]} for c in pre["checks"]],
            "load_average": load,
            "drivers": ex.restarts,
        }
        b["busy_share_of_cpus"] = round(busy, 4) if busy is not None else {"available": False, "reason": "/proc/stat of the CPUs could not be read"}
        if ref is not None:
            b["reference_messages_per_s"] = ref
        return b
