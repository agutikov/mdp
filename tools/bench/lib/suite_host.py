"""What the suite reads of the host and of the build, and nothing it changes (tools/bench/suite.py calls this).

`read_state` is the state dict `lib/suite_manifest.py` formats (mains power, platform profile, governor of the pinned CPUs, turbo, load, free disk,
`kernel.perf_event_paranoid`, the build, the tree, and `ready`: for each need of the items given whether it is met). A need that is a root step
(namespaces, offloads, buffers, a second host) is met when the runner's own read-back (`run.py SWEEP --dry-run --read-back`, which runs the
read-only `check` commands of tools/env and none of `up` or `down`) says no run of an item that needs it would be refused; the capability `perf`
is the program and the sysctl; `perf-kernel` is the sysctl at 1 or below. The test hooks are the runner's: MDP_ENV_SYS and MDP_ENV_PROC.
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.abspath(os.path.join(HERE, ".."))
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
sys.path.insert(0, BENCH)
from lib import hostenv, runner, suite_manifest as sm  # noqa: E402

PROGRAMS = ("perf", "strace", "iperf", "taskset", "setpriv", "ip", "tc", "ethtool")
WOULD_REFUSE = "would be REFUSED"


def paranoid():
    t = hostenv.read(hostenv.procroot() + "/sys/kernel/perf_event_paranoid")
    try:
        return int(t)
    except (TypeError, ValueError):
        return None


def turbo():
    sysr = hostenv.sysroot()
    no_turbo = hostenv.read(sysr + "/devices/system/cpu/intel_pstate/no_turbo")
    boost = hostenv.read(sysr + "/devices/system/cpu/cpufreq/boost")
    if no_turbo in ("0", "1"):
        return "off" if no_turbo == "1" else "on"
    if boost in ("0", "1"):
        return "on" if boost == "1" else "off"
    return "unknown"


def power_categories(reasons):
    """The kinds of reason the runner gave for `orientation only` (mains power, platform profile, governor): a change of state during an
    item is a change of this set."""
    out = set()
    for r in reasons:
        out.add("mains" if r.startswith("mains") else "profile" if r.startswith("platform profile") else "governor" if r.startswith("governor") else r)
    return sorted(out)


def build_info(build_dir):
    """What meson recorded of a build directory (build type, compiler, the added compiler flags); {"available": False} when it has not been set up."""
    info = os.path.join(build_dir, "meson-info")
    try:
        with open(os.path.join(info, "intro-buildoptions.json")) as f:
            opts = {o["name"]: o["value"] for o in json.load(f)}
        with open(os.path.join(info, "intro-compilers.json")) as f:
            comp = json.load(f)["host"]["cpp"]
    except (OSError, ValueError, KeyError):
        return {"available": False}
    return {"available": True, "buildtype": opts.get("buildtype"), "optimization": opts.get("optimization"), "cpp_args": opts.get("cpp_args"),
            "sanitizer": opts.get("b_sanitize"), "compiler": "%s %s" % (comp.get("id"), comp.get("version"))}


def readback_argv(item, entry, tool_run, runs_dir, extra):
    """The runner invocation that reads back one entry of an item: its own selection with `repeat=1` (the environment does not depend on the repeat)."""
    argv = [sys.executable, tool_run, entry["sweep"], "--dry-run", "--read-back", "--runs-dir", runs_dir]
    for o in entry.get("only", []):
        if not o.startswith("repeat="):
            argv += ["--only", o]
    return argv + ["--only", "repeat=1"] + list(extra)


def readback(item, tool_run, runs_dir, extra, env=None):
    """(ready, reason) of the environment an item's runs need, as the runner reads it."""
    reasons = []
    for entry in item.get("runs", []):
        p = subprocess.run(readback_argv(item, entry, tool_run, runs_dir, extra), cwd=ROOT, capture_output=True, text=True, env=env)
        refused = [l.strip() for l in p.stdout.splitlines() if WOULD_REFUSE in l]
        if p.returncode != 0:
            reasons.append("%s: the read-back failed (exit %d): %s" % (entry["sweep"], p.returncode, (p.stderr.strip().splitlines() or ["no message"])[-1]))
        elif refused:
            reasons.append("%s: %s" % (entry["sweep"], refused[0].split(WOULD_REFUSE + ":", 1)[-1].strip()))
    return (not reasons), "; ".join(reasons)


def read_state(m, items, runs_dir, build_text, tree, tool_run, runner_extra, label_name="unoptimized", env=None):
    """(state, details): the state dict of `suite_manifest` and the readings behind it (programs, why a need is not met)."""
    allowed = set(os.sched_getaffinity(0))
    cpus = hostenv.choose_cpus(1, allowed)[0] or sorted(allowed)[:1]
    power = hostenv.power_state(cpus)
    load = hostenv.load_average()
    probe = runs_dir
    while probe and not os.path.isdir(probe):
        probe = os.path.dirname(probe)
    free = shutil.disk_usage(probe or ROOT).free // (1 << 30)
    par = paranoid()
    programs = {p: shutil.which(p) for p in PROGRAMS}
    state = {"ac": bool(power["ac_online"]), "profile": power["platform_profile"] or "unknown",
             "governor": "/".join(sorted(power["governor"])) or "unknown", "turbo": turbo(),
             "load1": load[0] if load else 0.0, "disk_free_gib": int(free), "perf_event_paranoid": par if par is not None else "unknown",
             "build": build_text, "tree": tree, "ready": {}}
    why = {}
    needs = []
    for i in items:
        for n in i.get("needs", []):
            if n not in needs:
                needs.append(n)
    for n in needs:
        if n == "perf":
            state["ready"][n] = programs["perf"] is not None and par is not None and par <= 2
            if not state["ready"][n]:
                why[n] = "perf %s, kernel.perf_event_paranoid %s" % ("found" if programs["perf"] else "not found", par)
        elif n == "perf-kernel":
            state["ready"][n] = par is not None and par <= 1
            if not state["ready"][n]:
                why[n] = "kernel.perf_event_paranoid is %s" % par
    for n in needs:
        if n in state["ready"]:
            continue
        ok, reasons = any(n in i.get("needs", []) and i["kind"] in ("sweep", "drift") for i in items), []  # a need no read-back reaches is not confirmed
        for i in items:
            if n in i.get("needs", []) and i["kind"] in ("sweep", "drift"):
                good, r = readback(i, tool_run, runs_dir, runner_extra, env)
                if not good:
                    ok = False
                    reasons.append(r)
        state["ready"][n] = ok
        if reasons:
            why[n] = reasons[0]
    details = {"programs": programs, "not_ready": why, "cpus": hostenv.format_cpulist(cpus), "power_reasons": power["reasons"],
               "power_categories": power_categories(power["reasons"])}
    return state, details


def programs_text(programs):
    return "programs: " + ", ".join("%s %s" % (p, "found" if programs[p] else "NOT FOUND") for p in PROGRAMS)
