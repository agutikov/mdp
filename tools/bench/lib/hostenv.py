"""The host as the runner sees it: the environment checks of tools/env, the power state, the CPUs a run is pinned to, the
load of the host before a run. Everything here is read; nothing is changed (the governor and the platform profile are
the owner's to set, `tools/env/cpu.sh up` prints how).

Test hooks, the same as the environment scripts have: MDP_ENV_SYS (default /sys) and MDP_ENV_PROC (default /proc).
"""
import glob
import os
import subprocess
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
ENV_DIR = os.path.join(ROOT, "tools", "env")

RELAX = ["--governor", "any", "--profile", "any", "--no-ac"]  # what cpu.sh and loopback.sh are told when power is a label
CPU_SCRIPTS = ("cpu.sh", "loopback.sh")


def sysroot():
    return os.environ.get("MDP_ENV_SYS", "/sys")


def procroot():
    return os.environ.get("MDP_ENV_PROC", "/proc")


def read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return None


def parse_cpulist(text):
    out = []
    for part in (text or "").replace("\n", ",").split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            lo, hi = part.split("-", 1)
            out += list(range(int(lo), int(hi) + 1))
        else:
            out.append(int(part))
    return out


def format_cpulist(cpus):
    return ",".join(str(c) for c in sorted(cpus))


# ------------------------------------------------------------------------------------------------ environment checks

def check_argv(cmd, cpus, relax):
    """The argv of one `check` command of a plan, as the runner runs it: the CPU scripts are told that power is a label
    (`relax`) and the CPUs the run is pinned to (cpu.sh checks they are online)."""
    argv = list(cmd)
    script = os.path.basename(argv[0])
    if script in CPU_SCRIPTS and argv[-1] == "check":
        extra = list(RELAX) if relax else []
        if script == "cpu.sh" and cpus:
            extra += ["--app-cpu", format_cpulist(cpus)]
        argv = argv[:-1] + extra + argv[-1:]
    return argv


def run_check(cmd, env_dir=ENV_DIR, timeout=120):
    """Runs one check command (a path of the form tools/env/NAME.sh, taken from env_dir). status: held (exit 0), differs
    (exit 1), unavailable (anything else: the state could not be read, or the command is missing)."""
    script = os.path.join(env_dir, os.path.basename(cmd[0]))
    shown = " ".join(cmd)
    if not os.access(script, os.X_OK):
        return {"command": shown, "status": "unavailable", "exit_code": 127, "output": "%s is not executable" % script}
    try:
        r = subprocess.run([script] + list(cmd[1:]), capture_output=True, text=True, timeout=timeout, cwd=ROOT)
    except (OSError, subprocess.TimeoutExpired) as e:
        return {"command": shown, "status": "unavailable", "exit_code": 124, "output": str(e)}
    status = {0: "held", 1: "differs"}.get(r.returncode, "unavailable")
    return {"command": shown, "status": status, "exit_code": r.returncode, "output": (r.stdout + r.stderr).strip()}


def check_environment(run, cpus, relax, env_dir=ENV_DIR):
    """(results, refusal): every check of the run's environment; refusal is None, or why the run is not started."""
    results = []
    for cmd in run["environment"]["check"]:
        results.append(run_check(check_argv(cmd, cpus, relax), env_dir))
    bad = [r for r in results if r["status"] != "held"]
    if not bad:
        return results, None
    first = bad[0]
    lines = [l for l in first["output"].splitlines() if l.startswith(("FAIL", "unavailable")) or "unavailable" in l] or first["output"].splitlines()[-1:]
    detail = "%s %s (exit %d)%s" % (first["command"], first["status"], first["exit_code"], (": " + lines[0]) if lines else "")
    if run["environment"]["kind"] != "loopback":
        return results, "needs owner environment (O-067): " + detail
    return results, "environment check failed: " + detail


# --------------------------------------------------------------------------------------------------------- power state

def power_state(cpus):
    """The mains adapter, the platform profile and the governor of `cpus` as they are now, and whether numbers taken now
    are orientation only (anything but mains power, profile performance and governor performance, or unreadable)."""
    sysr = sysroot()
    ac = None
    for p in glob.glob(sysr + "/class/power_supply/*/online"):
        d = os.path.dirname(p)
        kind = read(d + "/type")
        if (kind == "Mains") or os.path.basename(d).startswith(("AC", "ADP")):
            v = read(p)
            if v is not None:
                ac = (v == "1") if ac is None else (ac or v == "1")
    profile = read(sysr + "/firmware/acpi/platform_profile")
    govs = {}
    for c in cpus:
        g = read("%s/devices/system/cpu/cpu%d/cpufreq/scaling_governor" % (sysr, c))
        if g:
            govs[g] = govs.get(g, 0) + 1
    reasons = []
    if ac is None:
        reasons.append("mains power state unknown")
    elif not ac:
        reasons.append("mains power offline (on battery)")
    if profile is None:
        reasons.append("platform profile unknown")
    elif profile != "performance":
        reasons.append("platform profile is %s, not performance" % profile)
    if not govs:
        reasons.append("governor of the run's CPUs unknown")
    elif set(govs) != {"performance"}:
        reasons.append("governor is %s on the run's CPUs, not performance" % ", ".join(sorted(govs)))
    return {"ac_online": ac, "platform_profile": profile, "governor": govs, "orientation_only": bool(reasons), "reasons": reasons}


# ------------------------------------------------------------------------------------------------------------------ CPUs

def siblings(cpu):
    got = parse_cpulist(read("%s/devices/system/cpu/cpu%d/topology/thread_siblings_list" % (sysroot(), cpu)))
    return tuple(got) if got else (cpu,)


def core_classes():
    """The CPU sets of a hybrid processor's core types, the performance cores first; [] for a processor with one type."""
    out = []
    for kind in ("cpu_core", "cpu_atom"):
        c = parse_cpulist(read("%s/devices/%s/cpus" % (sysroot(), kind)))
        if c:
            out.append(set(c))
    return out if len(out) == 2 else []


OVERCOMMIT_NOTE = "overcommitted: the CPU budget is %d and the CPUs this run may use are %d, so the processes share them"


def choose_cpus(n, allowed=None, overcommit=False):
    """(cpus, notes, runner_cpu): n CPUs for a run, the same for every run of a sweep. One hardware thread per physical
    core, the performance cores of a hybrid processor first, CPU 0 (where interrupts land) last. When there are not enough
    cores the notes say which compromise was made. runner_cpu is a CPU outside the set for the runner itself, or None. With `overcommit` (a run of the suite's
    quick scale in a lane narrower than its budget: never a result) every CPU that may be used is the set, shared by the processes, and the notes say so."""
    allowed = set(allowed if allowed is not None else os.sched_getaffinity(0))  # the mask excludes the CPUs that are offline
    classes = core_classes()
    ordered = []
    for cls in (classes or [allowed]):
        seen, groups = set(), []
        for c in sorted(cls & allowed):
            if c in seen:
                continue
            grp = tuple(x for x in siblings(c) if x in allowed)
            seen.update(grp)
            groups.append(grp)
        groups.sort(key=lambda g: (0 in g, g[0]))
        ordered.append(groups)
    firsts = [g[0] for groups in ordered for g in groups]
    seconds = [x for groups in ordered for g in groups for x in g[1:]]
    notes = []
    pick = firsts[:n]
    if len(pick) < n:
        notes.append("fewer than %d physical cores are available: hardware-thread siblings are used" % n)
        pick = (firsts + seconds)[:n]
    if classes and any(c not in classes[0] for c in pick):
        notes.append("the performance cores are not enough: efficiency cores are used")
    if len(pick) < n and overcommit and pick:
        pick = firsts + seconds
        notes.append(OVERCOMMIT_NOTE % (n, len(pick)))
        return sorted(pick), notes, None
    if len(pick) < n:
        return None, ["only %d CPUs are available to the runner, the CPU budget is %d" % (len(pick), n)], None
    rest = [c for c in sorted(allowed) if c not in pick]
    runner = None
    if rest:
        runner = (sorted(rest, key=lambda c: (c in classes[0]) if classes else 0) or rest)[0]
    return sorted(pick), notes, runner


def placement(pid):
    """Cpus_allowed_list of a process, from /proc."""
    text = read("%s/%d/status" % (procroot(), pid))
    for line in (text or "").splitlines():
        if line.startswith("Cpus_allowed_list:"):
            return line.split(":", 1)[1].strip()
    return None


# ---------------------------------------------------------------------------------------------------------------- load

def load_average():
    t = read(procroot() + "/loadavg")
    try:
        return [float(x) for x in t.split()[:3]]
    except (AttributeError, ValueError):
        return []


def _cpu_times():
    out = {}
    for line in (read(procroot() + "/stat") or "").splitlines():
        f = line.split()
        if f and f[0].startswith("cpu") and f[0] != "cpu":
            v = [int(x) for x in f[1:9]]
            idle = v[3] + v[4]  # idle + iowait
            out[int(f[0][3:])] = (sum(v), idle)
    return out


def busy_share(cpus, seconds=0.5):
    """Share of `cpus` that was busy (anything but idle) over `seconds`: other work on the CPUs the run is about to use."""
    a = _cpu_times()
    time.sleep(seconds)
    b = _cpu_times()
    shares = []
    for c in cpus:
        if c in a and c in b and b[c][0] > a[c][0]:
            shares.append(1.0 - (b[c][1] - a[c][1]) / (b[c][0] - a[c][0]))
    return sum(shares) / len(shares) if shares else None
