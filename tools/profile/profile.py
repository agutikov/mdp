#!/usr/bin/env python3
"""profile.py: one profile job per configuration. The command is the whole job; raw data and the command line stay in a folder.

    profile.py list                              the configurations (configs.toml): sweep point, what it asks, the finding ids
    profile.py check                             every configuration names a sweep, a variant and a point that exist
    profile.py run CONFIG [--out DIR] [...]      take the profile of one configuration
    profile.py run CONFIG --dry-run              print the plan (processes, perf commands) and start nothing

A configuration is one point of a committed sweep (tools/bench/sweeps/*.toml) run by the sweep's own plan: the same command lines,
the same CPUs (`hostenv.choose_cpus`, as the runner picks them), the same warm-up. The job:

  1. reads (never changes) the host: AC, platform profile, governor, load, `kernel.perf_event_paranoid`; the label of every
     number is `orientation only, profile=<x>, governor=<y>` unless that is performance on AC. A job that finds the host on
     battery or in the low-power profile, at the start or at the end, writes SET_ASIDE and exits 3: retake it.
  2. builds the `-g` release tree (`BENCH_CPP_ARGS=-g tools/bench_build.sh`: symbols, the same generated code) and starts the
     plan's processes pinned; a plan that offers a rate of the closed-loop maximum is first calibrated, as the runner does.
  3. after the warm-up, in windows of one run: `perf stat --per-thread` (cycles, instructions, branch and cache misses) over
     every process, then `perf record` of user-space cycles with DWARF call graphs; per thread, the `/proc` CPU time (user and
     system) and the context switches before and after each window; the resident size of each process every half second.
  4. when the run ends: the processes' own summaries (rates, sendmmsg/recvmmsg calls and datagrams: the batch fill), and a
     second, short run of the same plan with the counting operator new (`-Dcount_allocs=true` build, preloaded) for the
     allocations per message.
  5. folds the stacks per thread (`<process>-<thread>.folded`), draws them (flamegraph.py, stamped with the hash of the folded
     file), and writes `profile.json` and `summary.txt`: per thread busy share, user/system split, context switches per second,
     counters, the top self frames, allocations.

Kernel-side sampling needs `kernel.perf_event_paranoid` <= 1 (the job takes `cycles` without `:u` then, and says so); at 2 the
profile is user space only and the system share of a thread is read from /proc. Anything that needs root (tracepoints, eBPF, lock
profiling with `perf lock`) is not run: `summary.txt` names the command the owner may run.

Exit status: 0 profile taken, 2 the job could not run (the reason is printed), 3 set aside (battery or low-power).
"""
import argparse
import collections
import json
import os
import re
import shlex
import subprocess
import sys
import threading
import time
import types

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
for _p in (HERE, os.path.join(ROOT, "tools", "bench"), os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "collect")):
    if _p not in sys.path:
        sys.path.insert(0, _p)
import allocs  # noqa: E402
import flamegraph  # noqa: E402
import plan as planner  # noqa: E402
import sweep as sw  # noqa: E402
from lib import execute, hostenv, procs  # noqa: E402

CONFIGS = os.path.join(HERE, "configs.toml")
SWEEPS = os.path.join(ROOT, "tools", "bench", "sweeps")
CLK = os.sysconf("SC_CLK_TCK")
FREQ = 997  # Hz of the sampling
STACK = 8192  # bytes of stack copied per sample for the DWARF unwinder
HW_EVENTS = ("cycles", "instructions", "branch-misses", "cache-misses", "L1-dcache-load-misses")
LOW_POWER = ("low-power", "quiet", "power-saver")
STATUS_OK, STATUS_FAILED, STATUS_ASIDE = 0, 2, 3
GRACE_S = 60  # seconds beyond the load's end before a run is declared stuck: the peers' own drain timeout (30 s, src/peer/options.h) and a start-up and ending beyond it (F-056)


class JobError(Exception):
    pass


# ---------------------------------------------------------------------------------------------------------- configurations

def load_configs(path=CONFIGS):
    import tomllib
    with open(path, "rb") as f:
        return tomllib.load(f)


def value_matches(token, value):
    token = str(token)
    if isinstance(value, str):
        return token == value
    for parse in (float, sw.parse_seconds, sw.parse_bytes, sw.parse_percent):
        try:
            if abs(parse(token) - value) < 1e-9 * max(1.0, abs(value)):
                return True
        except (ValueError, TypeError):
            continue
    return False


def edited_sweep(path, edits, cfg, directory=None):
    """A copy of a sweep file with the lines of its [pinned] section `key = ...` replaced (the configuration's `pinned` table:
    key = TOML text of the value). A key the file does not pin is an error."""
    import tempfile
    lines = open(path).read().splitlines()
    section, out, done = None, [], set()
    for line in lines:
        m = re.match(r"\[(\w+)\]", line)
        if m:
            section = m.group(1)
        k = re.match(r"(\w+)\s*=", line)
        if section == "pinned" and k and k.group(1) in edits:
            line = "%s = %s" % (k.group(1), edits[k.group(1)])
            done.add(k.group(1))
        out.append(line)
    if done != set(edits):
        raise JobError("%s pins no %s" % (os.path.basename(path), ", ".join(sorted(set(edits) - done))))
    d = directory or tempfile.mkdtemp(prefix="profile_sweep_")
    os.makedirs(d, exist_ok=True)
    target = os.path.join(d, os.path.basename(path))
    open(target, "w").write("\n".join(out) + "\n")
    return target


def pick_run(cfg, name_dir=None):
    """The plan of repeat 1 of the configuration's point and variant; JobError when the sweep has none."""
    path = os.path.join(SWEEPS, cfg["sweep"] + ".toml")
    if not os.path.exists(path):
        raise JobError("no sweep file %s" % path)
    if cfg.get("pinned"):
        path = edited_sweep(path, cfg["pinned"], cfg, name_dir)
    sweep = sw.load(path)
    runs = [r for r in planner.expand(sweep) if r["repeat"] == 1 and r["variant"] == cfg["variant"]
            and value_matches(cfg["value"], list(r["vary"].values())[0])]
    if len(runs) != 1:
        raise JobError("%s: %d plans for variant %s at %s=%s" % (cfg["sweep"], len(runs), cfg["variant"], sweep.vary_param, cfg["value"]))
    return sweep, runs[0], path


def check_configs(configs):
    problems = []
    for name, cfg in sorted(configs.items()):
        for key in ("sweep", "variant", "value", "what"):
            if key not in cfg:
                problems.append("%s: no %s" % (name, key))
        if "requester_flags" in cfg:
            try:
                requester_flag_pairs(cfg)
            except JobError as e:
                problems.append("%s: %s" % (name, e))
        if "config" in cfg and not re.fullmatch(r"\w+=[^;=]+(;\w+=[^;=]+)*", cfg["config"]):
            problems.append("%s: config is not key=value pairs separated by `;`: %r" % (name, cfg["config"]))
        if all(k in cfg for k in ("sweep", "variant", "value")):
            try:
                pick_run(cfg)
            except (JobError, sw.SweepError, OSError) as e:
                problems.append("%s: %s" % (name, e))
    return problems


# ---------------------------------------------------------------------------------------------------------------- the host

def read_text(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return None


def paranoid_level():
    t = read_text("/proc/sys/kernel/perf_event_paranoid")
    return int(t) if t and re.fullmatch(r"-?\d+", t) else None


def host_state(cpus):
    """The state every number of the job carries: power, profile, governor, load, perf's permission."""
    p = hostenv.power_state(cpus)
    governors = sorted(p["governor"])
    label = "orientation only, profile=%s, governor=%s" % (p["platform_profile"] or "unknown", "+".join(governors) or "unknown")
    if not p["orientation_only"]:
        label = "results, profile=performance, governor=performance"
    aside = []
    if p["ac_online"] is False:
        aside.append("on battery")
    if p["platform_profile"] in LOW_POWER:
        aside.append("platform profile %s" % p["platform_profile"])
    return {"ac_online": p["ac_online"], "platform_profile": p["platform_profile"], "governor": p["governor"],
            "label": label, "set_aside": aside, "load_average": hostenv.load_average(), "perf_event_paranoid": paranoid_level()}


def perf_plan():
    """What the host lets the job do with perf: {"ok", "kernel", "events" prefix, "why", "owner"}."""
    level = paranoid_level()
    if subprocess.run(["which", "perf"], capture_output=True).returncode != 0:
        return {"ok": False, "why": "perf is not installed", "owner": None}
    if level is not None and level >= 3:
        return {"ok": False, "why": "kernel.perf_event_paranoid is %d: no unprivileged events" % level,
                "owner": "sudo sysctl -w kernel.perf_event_paranoid=2"}
    kernel = level is not None and level <= 1
    hybrid = os.path.isdir("/sys/devices/cpu_core")
    return {"ok": True, "kernel": kernel, "hybrid": hybrid, "level": level, "why": None,
            "owner": None if kernel else "sudo sysctl -w kernel.perf_event_paranoid=1   # adds the kernel's share of the samples and the counters"}


def event_list(plan):
    out = []
    for ev in HW_EVENTS:
        if plan["hybrid"]:
            out.append("cpu_core/%s/%s" % (ev, "" if plan["kernel"] else "u"))
        else:
            out.append(ev + ("" if plan["kernel"] else ":u"))
    return out


# --------------------------------------------------------------------------------------------------------- /proc snapshots

def snapshot(children):
    """{(process, tid): {comm, user, system, vol, invol}} of every thread of every process, user and system in seconds."""
    out = {}
    for name, child in children.items():
        pid = child.pid
        try:
            tids = os.listdir("/proc/%d/task" % pid)
        except OSError:
            continue
        for tid in tids:
            base = "/proc/%d/task/%s/" % (pid, tid)
            try:
                stat = open(base + "stat").read()
                comm = open(base + "comm").read().strip()
                status = open(base + "status").read()
            except OSError:
                continue
            rest = stat[stat.rindex(")") + 2:].split()
            ctx = dict(re.findall(r"^(voluntary_ctxt_switches|nonvoluntary_ctxt_switches):\s+(\d+)", status, re.M))
            out[(name, int(tid))] = {"comm": comm, "user": int(rest[11]) / CLK, "system": int(rest[12]) / CLK,
                                     "vol": int(ctx.get("voluntary_ctxt_switches", 0)), "invol": int(ctx.get("nonvoluntary_ctxt_switches", 0))}
    return out


def delta(before, after, seconds):
    """Per thread over a window: busy share (user, system), context switches per second."""
    rows = []
    for key in sorted(after, key=lambda k: (k[0], k[1])):
        a, b = after[key], before.get(key)
        if b is None:
            continue
        du, ds = a["user"] - b["user"], a["system"] - b["system"]
        rows.append({"process": key[0], "tid": key[1], "thread": a["comm"], "user": round(du / seconds, 4), "system": round(ds / seconds, 4),
                     "busy": round((du + ds) / seconds, 4), "vol_per_s": round((a["vol"] - b["vol"]) / seconds, 1),
                     "invol_per_s": round((a["invol"] - b["invol"]) / seconds, 1)})
    return rows


class RssSampler(threading.Thread):
    """The resident size of every process every half second: (seconds since the start, process, KiB)."""

    def __init__(self, children, t0):
        super().__init__(daemon=True)
        self.children, self.t0, self.rows, self.stop_ev = children, t0, [], threading.Event()

    def run(self):
        while not self.stop_ev.is_set():
            for name, child in list(self.children.items()):
                try:
                    for line in open("/proc/%d/status" % child.pid):
                        if line.startswith("VmRSS:"):
                            self.rows.append((round(time.monotonic() - self.t0, 2), name, int(line.split()[1])))
                except OSError:
                    pass
            self.stop_ev.wait(0.5)


# ------------------------------------------------------------------------------------------------------------------ perf

def pid_list(children):
    return ",".join(str(c.pid) for c in children.values())


def run_perf_stat(children, seconds, plan, out):
    """perf stat --per-thread over every process for `seconds`; {tid: {event: count}} or why not."""
    path = os.path.join(out, "perf-stat.csv")
    argv = ["perf", "stat", "-x,", "--per-thread", "-e", ",".join(event_list(plan)), "-p", pid_list(children), "-o", path, "--", "sleep", "%g" % seconds]
    r = subprocess.run(argv, capture_output=True, text=True)
    if r.returncode != 0:
        return argv, None, (r.stderr or r.stdout).strip()[:300]
    rows = collections.defaultdict(dict)
    for line in open(path):
        f = line.rstrip("\n").split(",")
        m = re.match(r"(.+)-(\d+)$", f[0]) if len(f) > 3 else None
        if not m or not re.fullmatch(r"\d+", f[1].strip() or "x"):
            continue
        ev = re.sub(r"^cpu_(core|atom)/|/u?$|:u$", "", f[3])
        key = int(m.group(2))
        rows[key][ev] = rows[key].get(ev, 0) + int(f[1])
    return argv, dict(rows), None


def run_perf_record(children, seconds, plan, out):
    data = os.path.join(out, "perf.data")
    ev = "cpu_core/cycles/%s" % ("" if plan["kernel"] else "u") if plan["hybrid"] else "cycles" + ("" if plan["kernel"] else ":u")
    argv = ["perf", "record", "-q", "-e", ev, "-F", str(FREQ), "--call-graph", "dwarf,%d" % STACK, "--user-callchains", "-p", pid_list(children),
            "-o", data, "--", "sleep", "%g" % seconds]
    r = subprocess.run(argv, capture_output=True, text=True)
    open(os.path.join(out, "perf-record.log"), "w").write(r.stderr + r.stdout)
    if r.returncode != 0 or not os.path.exists(data) or os.path.getsize(data) == 0:
        return argv, None, (r.stderr or r.stdout).strip()[:300]
    return argv, data, None


def simplify(sym):
    """A short frame name: template arguments and parameter lists dropped."""
    sym = sym.replace("(inlined)", "").replace("(anonymous namespace)", "{anon}").replace("operator()", "operator_call")
    sym = re.sub(r"\[clone [^\]]*\]", "", sym)
    out, depth = [], 0
    for ch in sym:
        if ch == "<":
            depth += 1
            if depth == 1:
                out.append("<>")
            continue
        if ch == ">" and depth:
            depth -= 1
            continue
        if depth == 0:
            out.append(ch)
    sym = re.sub(r"\(.*$", "", "".join(out))
    return sym.strip().replace(";", ":").replace(" ", "_") or "?"


FRAME = re.compile(r"^\s*[0-9a-f]+\s+(.*?)\s*(?:\(([^()]*)\))?\s*$")


def parse_script(text):
    """[(tid, [frames leaf first])] of `perf script -F tid,ip,sym,dso` output."""
    out, tid, stack = [], None, []
    for line in text.splitlines() + [""]:
        if not line.strip():
            if tid is not None and stack:
                out.append((tid, stack))
            tid, stack = None, []
        elif not line.startswith("\t"):
            m = re.match(r"\s*(\d+)", line)
            tid, stack = (int(m.group(1)) if m else None), []
        else:
            m = FRAME.match(line)
            if not m:
                continue
            sym, dso = m.group(1), m.group(2) or ""
            if dso == "inlined":
                dso = ""
            if not sym or sym == "[unknown]":
                sym = "[%s]" % (os.path.basename(dso) or "unknown")
            sym = simplify(sym)
            if not (stack and sym == stack[-1] and sym.startswith("[")):  # a run of unresolved frames of one library is one frame
                stack.append(sym)
    return out


def group_name(process):
    """Processes of one role (sender1 .. sender16) are one group."""
    return re.sub(r"\d+$", "", process) or process


def file_name(text):
    return re.sub(r"[^\w.-]", "_", text)


def fold(samples, owner):
    """{(group, thread comm): Counter of folded stacks}; `owner` maps a tid to (process, comm)."""
    out = collections.defaultdict(collections.Counter)
    for tid, stack in samples:
        if tid not in owner:
            continue
        proc, comm = owner[tid]
        out[(group_name(proc), comm)][";".join(reversed(stack))] += 1
    return out


def write_folded(stacks, path, min_samples=1):
    kept = {s: n for s, n in stacks.items() if n >= min_samples}
    with open(path, "w", encoding="utf-8") as f:
        for s in sorted(kept):
            f.write("%s %d\n" % (s, kept[s]))
    return sum(kept.values()), sum(stacks.values())


def tops(stacks, limit=14):
    """Self and inclusive share of the leading frames of one thread's stacks. A leaf in a library with no symbols (`[libc.so.6]`)
    is also listed under its caller: `[libc.so.6]<-caller`."""
    total = sum(stacks.values())
    self_c, incl, via = collections.Counter(), collections.Counter(), collections.Counter()
    for s, n in stacks.items():
        frames = s.split(";")
        self_c[frames[-1]] += n
        if frames[-1].startswith("[") and len(frames) > 1:
            k = len(frames) - 1
            while k > 0 and frames[k].startswith("["):
                k -= 1
            via["%s<-%s" % (frames[-1], frames[k])] += n
        for f in set(frames):
            incl[f] += n

    def pct(c):
        return [(f, round(100.0 * n / total, 2)) for f, n in c.most_common(limit)] if total else []
    return {"samples": total, "self": pct(self_c), "inclusive": pct(incl), "unresolved_by_caller": pct(via)[:8]}


# ----------------------------------------------------------------------------------------------------------------- the run

def with_config(argv, extra):
    """The same command line with the `--config` keys of `extra` (key=value pairs separated by `;`) set: a key the line already has
    takes the new value in its place (the sweeps pin some keys; a key given twice is refused), a new key is added at the end."""
    new = [kv for kv in extra.split(";") if kv]
    keys = {kv.partition("=")[0] for kv in new}
    out = list(argv)
    for i, a in enumerate(out[:-1]):
        if a == "--config":
            kept = [kv for kv in out[i + 1].split(";") if kv and kv.partition("=")[0] not in keys]
            out[i + 1] = ";".join(kept + new)
            return out
    return out + ["--config", ";".join(new)]


def with_flags(argv, flags):
    """The same command line with each `--flag value` of `flags` replaced where the command line has it and added where it has not."""
    out = list(argv)
    for flag, value in flags:
        for i, a in enumerate(out[:-1]):
            if a == flag:
                out[i + 1] = value
                break
        else:
            out += [flag, value]
    return out


def requester_flag_pairs(cfg):
    """[(flag, value)] of the configuration's `requester_flags` (text `--outstanding 16384 --x y`)."""
    words = shlex.split(cfg["requester_flags"])
    if len(words) % 2 or any(not w.startswith("--") for w in words[::2]):
        raise JobError("requester_flags is `--flag value` pairs: %r" % cfg["requester_flags"])
    return list(zip(words[::2], words[1::2]))


def with_duration(argv, seconds):
    """The same command line with `--duration` replaced (a process with none keeps what it has)."""
    out = list(argv)
    for i, a in enumerate(out[:-1]):
        if a == "--duration":
            out[i + 1] = "%gs" % seconds
    return out


def needs_reference(procs_plan):
    return any(re.search(r"\{(reference_rate|rate_mps|rate_bps)", a) for p in procs_plan for a in p["argv"])


def make_ctx(peer, cpus):
    return types.SimpleNamespace(peer=peer, bench_dir=None, build_dir=None, original_peer=None, no_record=True, cpu_text=cpus, repo=ROOT,
                                 build_original=None)


def build_peer(args):
    if args.peer:
        return args.peer
    env = dict(os.environ, BUILDTYPE="release", BENCH_CPP_ARGS="-g")
    r = subprocess.run([os.path.join(ROOT, "tools", "bench_build.sh")], env=env, capture_output=True, text=True)
    if r.returncode != 0:
        raise JobError("the -g build failed: " + r.stderr[-400:])
    return r.stdout.strip().splitlines()[-1]


class WrappedExecution(execute.Execution):
    """The processes of a plan, each behind `wrap(name)` (a command prefix placed after the pinning) and with `env(name)` as its
    environment: the counting operator new preloaded, or strace."""

    def __init__(self, *a, wrap=None, env=None, **kw):
        super().__init__(*a, **kw)
        self.wrap, self.env = wrap, env

    def start(self, i, name_suffix=""):
        pr = self.plan[i]
        argv = self.argv_of(pr)
        if self.wrap:
            argv = self.wrap(pr["name"]) + argv
        env = self.env(pr["name"]) if self.env else None
        child = procs.Child(pr["name"], argv, os.path.join(self.out, pr["name"] + ".log"), procs.prefix(self.cpus, pr.get("namespace")), env=env, cwd=ROOT)
        child.plan_index = i
        child.has_output = False
        self.children[pr["name"]] = child
        return child


def summaries_of(ex):
    return execute.summaries(types.SimpleNamespace(children={n: types.SimpleNamespace(has_output=True, argv=c.argv) for n, c in ex.children.items()
                                                            if "--json" in c.argv}))


def pick_numbers(s):
    """The figures of one process's own summary that the profile reads."""
    c = (s.get("stats") or {}).get("counters", {})
    io = (s.get("stats") or {}).get("io", {})
    keep = {k: s.get(k) for k in ("role", "msgs_per_s", "tx_messages", "rx_messages", "requests_sent", "responses_received", "cpu_user_s", "cpu_system_s",
                                  "cpu_ns_per_msg", "cpu_recv_thread_s", "cpu_send_thread_s", "cpu_app_threads_s", "send_queue_full_retries",
                                  "retransmitted_bytes_share", "request_recovery_ms", "rtt_us_p50", "confirm_us_p50", "tx_packets_per_s", "rx_packets_per_s",
                                  "reassembly_bytes_peak", "verification_clean", "late_sends", "schedule_lag_max_us") if k in s}
    for k in ("retransmissions_data", "retransmissions_confirmation", "tx_data_packets", "rx_queue_full", "blocks_dropped_limit", "datagrams_dropped"):
        if k in c:
            keep[k] = c[k]
    for k in ("sendmmsg_calls", "sendmmsg_datagrams", "recvmmsg_calls", "recvmmsg_datagrams"):
        if k in io:
            keep[k] = io[k]
    if io.get("sendmmsg_calls"):
        keep["send_batch_fill"] = round(io["sendmmsg_datagrams"] / io["sendmmsg_calls"], 3)
    if io.get("recvmmsg_calls"):
        keep["recv_batch_fill"] = round(io["recvmmsg_datagrams"] / io["recvmmsg_calls"], 3)
    return keep


def calibrate(sweep, run, ctx, work, seconds):
    """The closed-loop maximum of the point (messages/s of the load sources), as the runner's calibration run takes it."""
    p = dict(run["params"])
    p["offered_load"] = "max"
    if isinstance(p.get("burst_loss"), list):
        p["burst_loss"] = tuple(p["burst_loss"])
    plan = [dict(pr, argv=with_duration(pr["argv"], seconds)) for pr in planner.processes(sweep, p, run["variant"], 1)]
    os.makedirs(work, exist_ok=True)
    ex = execute.Execution(ctx, dict(run, _grace=GRACE_S), plan, work, collectors=False)
    try:
        ex.start_all()
        ex.watch(seconds + GRACE_S)
        ex.finish()
        rates = [s["msgs_per_s"] for n, s in summaries_of(ex).items() if s.get("role") in ("sender", "both") and s.get("msgs_per_s")]
    finally:
        procs.kill_all()
    if not rates:
        raise JobError("the calibration run produced no rate")
    return sum(rates) / len(rates)


def window_plan(a, run):
    """(warm, stat_s, record_s, tail_s) and the duration the processes are started for."""
    warm = run["warmup_s"] + 0.5
    stat_s, rec_s, tail = a.stat_seconds, a.record_seconds, 1.0 + a.extra_tail
    return warm, stat_s, rec_s, tail, warm + stat_s + rec_s + tail + 1.0


def run_job(name, cfg, a):
    out = os.path.abspath(a.out or os.path.join(ROOT, "runs", "profiles", name))
    sweep, run, sweep_path = pick_run(cfg)
    n = run["cpu_budget"]
    cpu_notes = []
    if a.cpus:
        cpus = hostenv.parse_cpulist(a.cpus)
    else:
        cpus, notes, _ = hostenv.choose_cpus(n, overcommit=a.parallel > 1)  # in a lane of the suite's parallel pass the processes share a lane narrower than the budget (F-055)
        if cpus is None:
            raise JobError(notes[0])
        cpu_notes = notes
    cpu_text = hostenv.format_cpulist(cpus)
    warm, stat_s, rec_s, tail, duration = window_plan(a, run)
    pplan = perf_plan()
    cmdline = "python3 tools/profile/profile.py " + " ".join(shlex.quote(x) for x in a.argv)
    if a.dry_run:
        for note in cpu_notes:
            print("note: " + note)
        print("configuration %s: %s, variant %s, %s=%s, repeat 1, CPUs %s" % (name, cfg["sweep"], cfg["variant"], list(run["vary"])[0], cfg["value"], cpu_text))
        for pr in run["processes"]:
            argv = with_duration(pr["argv"], duration)
            if cfg.get("config"):
                argv = with_config(argv, cfg["config"])
            if cfg.get("requester_flags") and "--dest" in argv:
                argv = with_flags(argv, requester_flag_pairs(cfg))
            print("  %-8s %s" % (pr["name"], shlex.join(argv)))
        print("  windows: warm-up %gs, perf stat %gs, perf record %gs, tail %gs; processes run for %gs" % (warm, stat_s, rec_s, tail, duration))
        print("  perf: %s" % ("; ".join(event_list(pplan)) if pplan["ok"] else "not run: " + pplan["why"]))
        return STATUS_OK
    if os.path.exists(out) and os.listdir(out) and not a.force:
        raise JobError("%s is not empty (--force replaces it)" % out)
    os.makedirs(out, exist_ok=True)
    state0 = host_state(cpus)
    busy = hostenv.busy_share(cpus, 0.5)
    state0["busy_share_of_the_cpus_before"] = None if busy is None else round(busy, 3)
    for f in ("SET_ASIDE",):
        if os.path.exists(os.path.join(out, f)):
            os.unlink(os.path.join(out, f))
    if state0["set_aside"] and not a.ignore_power:
        open(os.path.join(out, "SET_ASIDE"), "w").write("not taken: %s\n" % ", ".join(state0["set_aside"]))
        json.dump({"state_start": state0}, open(os.path.join(out, "state.json"), "w"), indent=1)
        print("%s: SET ASIDE at the start (%s); retake it" % (name, ", ".join(state0["set_aside"])), file=sys.stderr)
        return STATUS_ASIDE
    peer = build_peer(a)
    ctx = make_ctx(peer, cpu_text)
    raw = os.path.join(out, "raw")
    os.makedirs(raw, exist_ok=True)
    import shutil
    shutil.copy(sweep_path, os.path.join(raw, "sweep.toml"))
    reference = None
    procs_plan = run["processes"]
    if needs_reference(procs_plan):
        reference = calibrate(sweep, run, ctx, os.path.join(raw, "calibration"), a.calibration_seconds)
    procs_plan = [dict(pr, argv=with_duration(pr["argv"], duration)) for pr in procs_plan]
    if cfg.get("config"):
        procs_plan = [dict(pr, argv=with_config(pr["argv"], cfg["config"])) if pr["argv"][0] == "{mdp_peer}" else pr for pr in procs_plan]
    if cfg.get("requester_flags"):
        procs_plan = [dict(pr, argv=with_flags(pr["argv"], requester_flag_pairs(cfg))) if "--dest" in pr["argv"] else pr for pr in procs_plan]
    log = {"command": cmdline, "configuration": name, "config": cfg, "peer": peer, "cpus": cpu_text, "reference_msgs_per_s": reference,
           "cpu_notes": cpu_notes, "parallel": a.parallel, "state_start": state0, "perf": pplan, "windows": {"warm_s": warm, "stat_s": stat_s, "record_s": rec_s, "tail_s": tail, "duration_s": duration}}
    ex = execute.Execution(ctx, dict(run, _grace=GRACE_S), procs_plan, raw, ref=reference, collectors=False)
    commands, sections = [], {}
    try:
        ex.start_all()
        t0 = time.monotonic()
        sampler = RssSampler(ex.children, t0)
        sampler.start()
        for pr in ex.plan:
            commands.append("%s: %s" % (pr["name"], shlex.join(procs.prefix(cpu_text) + ex.argv_of(pr))))
        time.sleep(max(0.0, warm - (time.monotonic() - t0)))
        # window 1: counters (nothing else perturbs the processes)
        snap0 = snapshot(ex.children)
        win = {"stat": [round(time.monotonic() - t0, 2), None], "record": [None, None]}
        if pplan["ok"]:
            argv, counters, why = run_perf_stat(ex.children, stat_s, pplan, raw)
            commands.append(shlex.join(argv))
            sections["counters"] = counters if counters is not None else {"unavailable": why}
        else:
            time.sleep(stat_s)
            sections["counters"] = {"unavailable": pplan["why"]}
        snap1 = snapshot(ex.children)
        win["stat"][1] = win["record"][0] = round(time.monotonic() - t0, 2)
        sections["threads_counters_window"] = delta(snap0, snap1, stat_s)
        # window 2: samples
        data = None
        if pplan["ok"]:
            argv, data, why = run_perf_record(ex.children, rec_s, pplan, raw)
            commands.append(shlex.join(argv))
            if data is None:
                sections["record_unavailable"] = why
        else:
            time.sleep(rec_s)
        snap2 = snapshot(ex.children)
        win["record"][1] = round(time.monotonic() - t0, 2)
        sections["threads_record_window"] = delta(snap1, snap2, rec_s)
        sections["window_times_s"] = win
        owner = {}
        for snap in (snap0, snap1, snap2):
            for (proc, tid), v in snap.items():
                owner[tid] = (proc, v["comm"])
        if isinstance(sections.get("counters"), dict) and "unavailable" not in sections["counters"]:
            sections["counters"] = {"%s/%s-%d" % (owner[t][0], owner[t][1], t): ev for t, ev in sorted(sections["counters"].items()) if t in owner}
        sections["owner"] = {str(t): list(v) for t, v in owner.items()}
        sections["state_between"] = host_state(cpus)
        ex.watch(duration + GRACE_S)
        sampler.stop_ev.set()
        ex.finish()
        sections["summaries"] = {n: pick_numbers(s) for n, s in summaries_of(ex).items()}
    finally:
        procs.kill_all()
    log["state_end"] = host_state(cpus)
    log.update(sections)
    log["rss_kib"] = sampler.rows
    log["window_rates"] = window_rates(raw, ex.children, sections["window_times_s"])
    aside = sorted(set(log["state_end"]["set_aside"]) | set(sections["state_between"]["set_aside"]))
    log["allocations"] = {"unavailable": "not asked (--no-allocs)"}
    log["syscalls"] = {"unavailable": "not asked (--no-syscalls)"}
    if not a.no_allocs:
        log["allocations"] = alloc_pass(run, procs_plan, ctx, raw, a.alloc_lib or allocs.find_lib(os.path.join(ROOT, "build", "alloc")), a, reference)
    if not a.no_syscalls:
        log["syscalls"] = syscall_pass(run, procs_plan, ctx, raw, a, reference)
    log["set_aside"] = aside
    open(os.path.join(out, "command.txt"), "w").write(cmdline + "\n\n" + "\n".join(commands) + "\n")
    json.dump({"state_start": state0, "state_between": sections["state_between"], "state_end": log["state_end"]}, open(os.path.join(out, "state.json"), "w"), indent=1)
    derive(out, name, cfg, log, data, a)
    if aside and not a.ignore_power:
        open(os.path.join(out, "SET_ASIDE"), "w").write("not usable: %s\n" % ", ".join(aside))
        print("%s: SET ASIDE (%s during the job); retake it" % (name, ", ".join(aside)), file=sys.stderr)
        return STATUS_ASIDE
    if a.publish:
        publish(out, a.publish)
    print(render_summary(name, cfg, log))
    print("written: " + os.path.relpath(out, ROOT))
    return STATUS_OK


def derive(out, name, cfg, log, data, a):
    """From the raw data of a job: the folded stacks, the pictures, profile.json and summary.txt (also what `render` re-does)."""
    derived = os.path.join(out, "derived")
    if os.path.isdir(derived):
        import shutil
        shutil.rmtree(derived)
    os.makedirs(derived)
    log["threads_top"] = {}
    log["samples"] = 0
    if data:
        owner = {int(t): tuple(v) for t, v in log["owner"].items()}
        r = subprocess.run(["perf", "script", "-i", data, "-F", "tid,ip,sym,dso"], capture_output=True, text=True)
        samples = parse_script(r.stdout)
        folded = fold(samples, owner)
        log["samples"] = len(samples)
        for (group, comm), stacks in sorted(folded.items()):
            base = os.path.join(derived, "%s-%s" % (file_name(group), file_name(comm)))
            if sum(stacks.values()) < a.min_thread_samples:
                continue
            t = tops(stacks)
            if cfg.get("pictures", True):
                kept, total = write_folded(stacks, base + ".folded", a.min_stack_samples)
                flamegraph.write(base + ".folded", title="%s %s %s (%s)" % (name, group, comm, log["state_start"]["label"]))
                t["kept_samples"], t["stack_samples"] = kept, total
            log["threads_top"]["%s/%s" % (group, comm)] = t
    json.dump(log, open(os.path.join(out, "profile.json"), "w"), indent=1, sort_keys=True)
    open(os.path.join(out, "summary.txt"), "w").write(render_summary(name, cfg, log))


def series_rate(path, key, t_a, t_b):
    """Per second change of an instance counter of a process's series between two times (milliseconds from its start), or None."""
    import csv
    rows = []
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            if r.get("scope") == "instance" and r.get(key, "") != "":
                rows.append((int(r["t_ms"]), int(r[key])))
    if len(rows) < 2:
        return None

    def at(t):
        best = min(rows, key=lambda x: abs(x[0] - t))
        return best
    (ta, va), (tb, vb) = at(t_a * 1000), at(t_b * 1000)
    return (vb - va) / ((tb - ta) / 1000.0) if tb > ta else None


def window_rates(raw, children, win):
    """Data datagrams per second the processes sent, summed, over the counter window and over the sampling window: how much the
    sampling slows the processes (the times are the job's clock, the series' the process's own: an offset of a fraction of a second)."""
    out = {}
    for label, (t_a, t_b) in win.items():
        if t_a is None or t_b is None:
            continue
        total = 0.0
        for name in children:
            path = os.path.join(raw, name + ".csv")
            if os.path.exists(path):
                v = series_rate(path, "tx_data_packets", t_a, t_b)
                total += v or 0.0
        out[label] = round(total, 1)
    return out


def handled(s):
    """Messages (requests, one-way messages) a process sent or received over its life."""
    return max(s.get("tx_messages") or 0, s.get("rx_messages") or 0)


def counted_pass(run, procs_plan, ctx, work, seconds, reference, **kw):
    """The plan run once more for `seconds` (after its warm-up) with a wrapper; the processes' own summaries."""
    os.makedirs(work, exist_ok=True)
    seconds = run["warmup_s"] + seconds
    plan = [dict(pr, argv=with_duration(pr["argv"], seconds)) for pr in procs_plan]
    ex = WrappedExecution(ctx, dict(run, _grace=GRACE_S), plan, work, ref=reference, collectors=False, **kw)
    try:
        ex.start_all()
        ex.watch(seconds + GRACE_S)
        ex.finish()
        return plan, {n: pick_numbers(s) for n, s in summaries_of(ex).items()}
    finally:
        procs.kill_all()


def alloc_pass(run, procs_plan, ctx, raw, lib, a, reference=None):
    if not lib:
        return {"unavailable": "no -Dcount_allocs=true build (build/alloc: `meson setup build/alloc -Dcount_allocs=true && ninja -C build/alloc`)"}
    work = os.path.join(raw, "allocs")
    try:
        plan, sums = counted_pass(run, procs_plan, ctx, work, a.alloc_seconds, reference,
                                  env=lambda name: allocs.preload_env(lib, os.path.join(work, name + ".allocs")))
    except (execute.RunError, procs.StartError) as e:
        return {"unavailable": "the counted run failed: %s" % e}
    out = {}
    for pr in plan:
        c = allocs.read_counts(os.path.join(work, pr["name"] + ".allocs"))
        if not c.get("available"):
            out[pr["name"]] = {"unavailable": c.get("reason", "no counts")}
            continue
        msgs = handled(sums.get(pr["name"], {}))
        row = {"allocations": c.get("allocations"), "allocated_bytes": c.get("allocated_bytes"), "messages_handled": msgs}
        if msgs and c.get("allocations") is not None:
            row["allocations_per_message"] = round(c["allocations"] / msgs, 3)
            row["allocated_bytes_per_message"] = round(c["allocated_bytes"] / msgs, 1)
        out[pr["name"]] = row
    return out


STRACE_CALLS = ("futex,sendmmsg,recvmmsg,sendto,recvfrom,sendmsg,recvmsg,read,write,poll,ppoll,epoll_wait,epoll_pwait,select,pselect6,nanosleep,"
                "clock_nanosleep,sched_yield,madvise,mmap,munmap,brk,eventfd2,timerfd_settime")


def parse_strace(text):
    """{syscall: calls} of the table `strace -c` writes (the last column is the name, the fourth the calls)."""
    out = {}
    for line in text.splitlines():
        f = line.split()
        if len(f) >= 5 and re.fullmatch(r"[\d,.]+", f[0]) and f[3].isdigit():
            out[f[-1]] = out.get(f[-1], 0) + int(f[3])
    return out


def syscall_pass(run, procs_plan, ctx, raw, a, reference=None):
    """System calls by name per process, from strace (the calls named in STRACE_CALLS, the others not stopped at). strace slows the
    processes a good deal: the figures are counts per message, not rates, and the batches differ from an untraced run."""
    if subprocess.run(["which", "strace"], capture_output=True).returncode != 0:
        return {"unavailable": "strace is not installed"}
    work = os.path.join(raw, "strace")
    os.makedirs(work, exist_ok=True)
    wrap = lambda name: ["strace", "-f", "-c", "-S", "calls", "-o", os.path.join(work, name + ".strace"), "--seccomp-bpf", "-e", "trace=" + STRACE_CALLS]  # noqa: E731
    try:
        plan, sums = counted_pass(run, procs_plan, ctx, work, a.alloc_seconds, reference, wrap=wrap)
    except (execute.RunError, procs.StartError) as e:
        return {"unavailable": "the traced run failed: %s" % e}
    out = {}
    for pr in plan:
        path = os.path.join(work, pr["name"] + ".strace")
        calls = parse_strace(open(path).read()) if os.path.exists(path) else {}
        msgs = handled(sums.get(pr["name"], {}))
        out[pr["name"]] = {"messages_handled": msgs, "calls": calls,
                           "per_message": {k: round(v / msgs, 3) for k, v in calls.items()} if msgs else {}}
    return out


def group_rows(rows):
    """Thread rows of processes of one role (req1 .. req16) as one row per (role, thread): count, mean and largest busy share."""
    groups = collections.defaultdict(list)
    for r in rows:
        groups[(group_name(r["process"]), r["thread"])].append(r)
    out = []
    for (g, thread), rs in sorted(groups.items()):
        n = len(rs)
        out.append({"process": g, "thread": thread, "threads": n, "busy": sum(r["busy"] for r in rs) / n, "busy_max": max(r["busy"] for r in rs),
                    "user": sum(r["user"] for r in rs) / n, "system": sum(r["system"] for r in rs) / n,
                    "vol_per_s": sum(r["vol_per_s"] for r in rs) / n, "invol_per_s": sum(r["invol_per_s"] for r in rs) / n})
    return out


def group_counters(c):
    """Counters of threads of one role, summed per (role, thread)."""
    out = collections.defaultdict(lambda: collections.Counter())
    for key, ev in c.items():
        proc, _, rest = key.partition("/")
        thread = rest.rpartition("-")[0]
        out[(group_name(proc), thread)].update(ev)
    return out


def rss_lines(rows):
    """[(seconds, process, KiB)] as lines: per role, the largest resident size of its processes near the start, the middle and the end."""
    by = collections.defaultdict(list)
    for t, name, kib in rows:
        by[name].append((t, kib))
    roles = collections.defaultdict(list)
    for name, v in by.items():
        roles[group_name(name)].append(v)
    out = []
    for g, series in sorted(roles.items()):
        end = max(t for v in series for t, _ in v)

        def at(frac):
            t = frac * end
            return max(min(v, key=lambda x: abs(x[0] - t))[1] for v in series) / 1024.0
        out.append("  %-6s %8.1f %8.1f %8.1f   (the run: %.1f s)" % (g, at(0.1), at(0.5), at(1.0), end))
    return out


def render_summary(name, cfg, log):
    L = ["profile %s: %s" % (name, cfg["what"]), "label: %s" % log["state_start"]["label"],
         "build: %s; CPUs %s; perf: %s" % (log["peer"], log["cpus"], "ok (%s)" % ("kernel and user" if log["perf"].get("kernel") else "user space only")
                                            if log["perf"]["ok"] else "not run: " + log["perf"]["why"])]
    if log.get("reference_msgs_per_s"):
        L.append("calibrated closed-loop maximum: %.0f messages/s" % log["reference_msgs_per_s"])
    for note in log.get("cpu_notes") or []:
        L.append("note: " + note + (" (a lane of the suite's parallel pass: never a result)" if log.get("parallel", 1) > 1 else ""))
    L += ["", "threads over the counter window (no sampling running; a role with several processes: the mean and the largest of its threads):",
          "busy share of one CPU, user + system, context switches per second",
          "%-8s %-14s %4s %7s %7s %6s %6s %9s %9s" % ("role", "thread", "n", "busy", "max", "user", "system", "vol/s", "invol/s")]
    for r in group_rows(log["threads_counters_window"]):
        if r["busy"] >= 0.005 or r["vol_per_s"] >= 10:
            L.append("%-8s %-14s %4d %7.3f %7.3f %6.3f %6.3f %9.0f %9.0f" % (r["process"], r["thread"], r["threads"], r["busy"], r["busy_max"], r["user"],
                                                                         r["system"], r["vol_per_s"], r["invol_per_s"]))
    c = log.get("counters", {})
    if c and "unavailable" not in c:
        L += ["", "hardware counters per thread (user space), over the same window: IPC, branch misses and cache misses per 1000 instructions"]
        for (g, thread), ev in sorted(group_counters(c).items()):
            cyc, ins = ev.get("cycles", 0), ev.get("instructions", 0)
            if cyc >= 1e7:
                L.append("  %-8s %-14s IPC %.2f  branch-miss %.2f  LLC-miss %.3f  L1d-miss %.2f /1000 ins" % (
                    g, thread, ins / cyc, 1000 * ev.get("branch-misses", 0) / max(ins, 1), 1000 * ev.get("cache-misses", 0) / max(ins, 1),
                    1000 * ev.get("L1-dcache-load-misses", 0) / max(ins, 1)))
    elif c:
        L += ["", "hardware counters: not run: %s" % c["unavailable"]]
    L += ["", "own summaries of the processes (key figures)"]
    shown = sorted(log.get("summaries", {}).items())
    if len(shown) > 4:
        L.append("  (%d processes; the first of each role is shown, all are in profile.json)" % len(shown))
        first = {}
        for n, s in shown:
            first.setdefault(group_name(n), (n, s))
        shown = sorted(first.values())
    for n, s in shown:
        L.append("  %s: %s" % (n, ", ".join("%s=%s" % (k, ("%.4g" % v) if isinstance(v, float) else v) for k, v in sorted(s.items()) if v not in (0, None, "")
                                           and k not in ("rtt_us_p50", "confirm_us_p50", "late_sends"))))
    wr = log.get("window_rates") or {}
    if wr.get("stat") and wr.get("record"):
        L += ["", "data datagrams a second sent by all processes (series; the job's clock against the processes': an offset of a fraction of a second): "
                  "%.0f over the counter window, %.0f over the sampling window (%+.0f%%)" % (wr["stat"], wr["record"], 100.0 * (wr["record"] / wr["stat"] - 1))]
    rss = rss_lines(log.get("rss_kib") or [])
    if rss:
        L += ["", "resident size (MiB) at the start, the middle and the end of the run, the largest of the role's processes"] + rss
    al = log.get("allocations", {})
    L += ["", "allocations (counting operator new, a separate run of the same plan; per message sent or received)"]
    if "unavailable" in al:
        L.append("  not run: %s" % al["unavailable"])
    else:
        roles = collections.defaultdict(list)
        for n, v in sorted(al.items()):
            roles[group_name(n)].append(v)
        for g, rows in sorted(roles.items()):
            rows = [r for r in rows if "allocations" in r]
            msgs = sum(r["messages_handled"] for r in rows)
            if rows and msgs:
                L.append("  %-6s %d process(es): %.2f allocations and %.0f bytes requested per message (%d messages)" % (
                    g, len(rows), sum(r["allocations"] for r in rows) / msgs, sum(r["allocated_bytes"] for r in rows) / msgs, msgs))
    sc = log.get("syscalls", {})
    L += ["", "system calls per message (strace of a separate run of the same plan: it slows the processes, so the batches are not those of an untraced run)"]
    if "unavailable" in sc:
        L.append("  not run: %s" % sc["unavailable"])
    else:
        roles = collections.defaultdict(lambda: [collections.Counter(), 0])
        for n, v in sorted(sc.items()):
            roles[group_name(n)][0].update(v["calls"])
            roles[group_name(n)][1] += v["messages_handled"]
        for g, (calls, msgs) in sorted(roles.items()):
            if msgs:
                L.append("  %-6s %s" % (g, ", ".join("%s %.3g" % (k, v / msgs) for k, v in calls.most_common(8))))
    for thread, t in sorted(log.get("threads_top", {}).items()):
        L += ["", "samples of %s (%d, user-space cycles): self %% of the leading frames" % (thread, t["samples"])]
        L += ["  %6.2f  %s" % (p, f) for f, p in t["self"][:8]]
        if t.get("unresolved_by_caller"):
            L += ["  unresolved leaves by caller: " + ", ".join("%s %.1f%%" % (f, p) for f, p in t["unresolved_by_caller"][:4])]
    if log["perf"].get("owner"):
        L += ["", "not run (needs root; for the owner): %s" % log["perf"]["owner"]]
    L += ["", "not run (needs root or eBPF; for the owner): `sudo perf lock record -p PID -- sleep 5 && perf lock report` (lock contention), "
              "`sudo bpftrace -e 'tracepoint:syscalls:sys_enter_* /pid == PID/ { @[probe] = count(); }'` (syscall counts)"]
    return "\n".join(L) + "\n"


def publish(out, dest):
    """The small derived files (folded stacks, pictures, summary, json, commands) into dest; the raw folder stays."""
    import shutil
    os.makedirs(dest, exist_ok=True)
    for f in ("summary.txt", "command.txt", "state.json"):
        shutil.copy(os.path.join(out, f), os.path.join(dest, f))
    prof = json.load(open(os.path.join(out, "profile.json")))
    json.dump(prof, open(os.path.join(dest, "profile.json"), "w"), indent=1, sort_keys=True)
    dd = os.path.join(out, "derived")
    for f in sorted(os.listdir(dd)):
        shutil.copy(os.path.join(dd, f), os.path.join(dest, f))


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    sub.add_parser("check")
    ra = sub.add_parser("rates", help="the rate of each job folder over its counter window and its sampling window")
    ra.add_argument("folders", nargs="+")
    rr = sub.add_parser("render", help="derive the folded stacks, pictures, profile.json and summary.txt again from a job's raw data")
    rr.add_argument("config")
    rr.add_argument("--out", help="the job's folder (default runs/profiles/CONFIG)")
    rr.add_argument("--min-stack-samples", type=int, default=2)
    rr.add_argument("--min-thread-samples", type=int, default=20)
    r = sub.add_parser("run")
    r.add_argument("config")
    r.add_argument("--out", help="the job's folder (default runs/profiles/CONFIG, git-ignored)")
    r.add_argument("--publish", help="copy the small derived files here (results/profiles/CONFIG)")
    r.add_argument("--dry-run", action="store_true")
    r.add_argument("--force", action="store_true", help="replace a non-empty folder")
    r.add_argument("--cpus", help="CPU list instead of the runner's choice")
    r.add_argument("--peer", help="mdp_peer to run (default: the -g release build)")
    r.add_argument("--alloc-lib", help="libmdp_count_allocs.so (default: build/alloc)")
    r.add_argument("--no-allocs", action="store_true")
    r.add_argument("--no-syscalls", action="store_true")
    r.add_argument("--extra-tail", type=float, default=None, help="seconds the processes run on after the windows (default: the configuration's tail_s, or 0)")
    r.add_argument("--stat-seconds", type=float, default=4.0)
    r.add_argument("--record-seconds", type=float, default=6.0)
    r.add_argument("--alloc-seconds", type=float, default=4.0)
    r.add_argument("--calibration-seconds", type=float, default=6.0)
    r.add_argument("--min-stack-samples", type=int, default=2, help="a stack seen fewer times is not written to the folded file")
    r.add_argument("--min-thread-samples", type=int, default=20)
    r.add_argument("--ignore-power", action="store_true", help="do not set the job aside on battery or in the low-power profile (tests)")
    r.add_argument("--smoke", action="store_true", help="short windows for tests and the gate: never results")
    r.add_argument("--parallel", type=int, default=1, metavar="N", help="this job runs beside N-1 other items of the suite, each on CPUs of its own (the suite's --jobs N, only with its quick scale or smoke profile): "
                   "a lane narrower than the job's CPU budget is used whole, the processes sharing its CPUs, and the job says so; never results")
    r.add_argument("--configs", help="a file of more configurations, in the format of configs.toml (the suite's `auto-` jobs: the points its data selects)")
    a = ap.parse_args(argv)
    configs = load_configs()
    if getattr(a, "configs", None):
        extra = load_configs(a.configs)
        problems = check_configs(extra)
        if problems or set(extra) & set(configs):
            print("profile: %s: %s" % (a.configs, "; ".join(problems) or "a name that configs.toml has: " + ", ".join(sorted(set(extra) & set(configs)))), file=sys.stderr)
            return STATUS_FAILED
        configs.update(extra)
    if a.cmd == "rates":
        for d in a.folders:
            p = json.load(open(os.path.join(d, "profile.json"))) if os.path.isdir(d) else json.load(open(d))
            wr = p.get("window_rates") or {}
            print("%-34s data datagrams/s: counter window %s, sampling window %s; %s" % (
                p.get("configuration", d), wr.get("stat"), wr.get("record"), p["state_start"]["label"]))
        return 0
    if a.cmd == "list":
        for name, cfg in sorted(configs.items()):
            print("%-24s %s %s %s=%s  %s  [%s]" % (name, cfg["sweep"], cfg["variant"], "value", cfg["value"], cfg["what"], ", ".join(cfg.get("findings", []))))
        return 0
    if a.cmd == "check":
        problems = check_configs(configs)
        for p in problems:
            print("profile: FAIL: " + p, file=sys.stderr)
        print("profile: %d configuration(s) checked" % len(configs))
        return 1 if problems else 0
    if a.config not in configs:
        print("profile: no configuration %r (profile.py list)" % a.config, file=sys.stderr)
        return STATUS_FAILED
    if a.cmd == "render":
        out = os.path.abspath(a.out or os.path.join(ROOT, "runs", "profiles", a.config))
        log = json.load(open(os.path.join(out, "profile.json")))
        data = os.path.join(out, "raw", "perf.data")
        derive(out, a.config, configs[a.config], log, data if os.path.exists(data) else None, a)
        print("rendered: " + os.path.relpath(out, ROOT))
        return STATUS_OK
    a.argv = argv
    if a.extra_tail is None:
        a.extra_tail = float(configs[a.config].get("tail_s", 0))
    if a.parallel < 1 or (a.parallel > 1 and not a.smoke):
        print("profile.py: --parallel N (N at least 1) goes with --smoke: a job taken beside other work is never a result", file=sys.stderr)
        return STATUS_FAILED
    if a.smoke:
        a.stat_seconds = a.record_seconds = a.alloc_seconds = 1.0
        a.calibration_seconds = 2.0
        a.min_thread_samples = 1
    try:
        return run_job(a.config, configs[a.config], a)
    except (JobError, execute.RunError, execute.Refused, procs.StartError) as e:
        print("profile: %s: %s" % (a.config, e), file=sys.stderr)
        return STATUS_FAILED


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
