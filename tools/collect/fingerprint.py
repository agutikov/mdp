#!/usr/bin/env python3
"""Environment fingerprint: what a measurement ran on, recorded with the measurement.

  fingerprint.py [--build-dir DIR] [--interface IF ...] [--out FILE]

Kernel, CPU model, SMT, governor, turbo, power source and profile, sysctls that matter to UDP, per interface the MTU,
qdisc and offload flags, the build type and compile flags, the git commit and whether the tree was dirty. Everything is
read; nothing is written or changed (the governor and the platform profile are read, never set). Names that identify
the host or its user (host name, home directory, user name of git) are not recorded, and the paths under the home
directory and the repository are shortened.

For import (the benchmark runner uses it too):

    sys.path.insert(0, "tools/collect"); import fingerprint
    fp = fingerprint.fingerprint(build_dir="build")
"""
import argparse
import glob
import json
import os
import platform
import re
import socket
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import common  # noqa: E402

REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
SYSFS_CPU = "/sys/devices/system/cpu"
BUILD_OPTIONS = ("buildtype", "optimization", "debug", "cpp_std", "b_sanitize", "b_lto", "b_ndebug", "warning_level",
                 "mdp_trace", "count_allocs")
OFFLOADS = ("rx-checksumming", "tx-checksumming", "scatter-gather", "tcp-segmentation-offload", "generic-segmentation-offload",
            "generic-receive-offload", "large-receive-offload", "tx-udp-segmentation", "rx-udp-gro-forwarding", "rx-gro-list")


def read(path):
    text, why = common.read_text(path)
    return (text.strip() if text is not None else None), why


def run(cmd, timeout=10, cwd=None):
    """Output of an unprivileged command, or (None, reason)."""
    tool = common.which(cmd[0])
    if tool is None:
        return None, "%s not found in PATH" % cmd[0]
    try:
        r = subprocess.run([tool] + cmd[1:], capture_output=True, text=True, timeout=timeout, cwd=cwd)
    except (OSError, subprocess.TimeoutExpired) as e:
        return None, "%s failed: %s" % (cmd[0], e)
    if r.returncode != 0:
        return None, "%s exited %d: %s" % (cmd[0], r.returncode, r.stderr.strip()[:100])
    return r.stdout, None


def or_unavailable(value, why, **extra):
    return value if value is not None else common.unavailable(why, **extra)


def cpu_section():
    info, why = read("/proc/cpuinfo")
    out = common.ok()
    model = re.search(r"^model name\s*:\s*(.+)$", info or "", re.M)
    out["model"] = or_unavailable(model.group(1).strip() if model else None, why or "no model name in /proc/cpuinfo")
    out["logical_cpus"] = os.cpu_count()
    smt, why = read(SYSFS_CPU + "/smt/active")
    out["smt_active"] = or_unavailable(None if smt is None else smt == "1", why)
    hybrid = {}
    for kind in ("cpu_core", "cpu_atom"):
        cpus, _ = read("/sys/devices/%s/cpus" % kind)
        if cpus:
            hybrid[kind] = cpus
    out["hybrid_core_types"] = hybrid if hybrid else "none"
    govs = {}
    for p in glob.glob(SYSFS_CPU + "/cpu[0-9]*/cpufreq/scaling_governor"):
        g, _ = read(p)
        if g:
            govs[g] = govs.get(g, 0) + 1
    out["governor"] = govs if govs else common.unavailable("no cpufreq scaling_governor in sysfs")
    drv, why = read(SYSFS_CPU + "/cpu0/cpufreq/scaling_driver")
    out["scaling_driver"] = or_unavailable(drv, why)
    turbo = common.unavailable("neither intel_pstate/no_turbo nor cpufreq/boost in sysfs")
    no_turbo, _ = read(SYSFS_CPU + "/intel_pstate/no_turbo")
    boost, _ = read(SYSFS_CPU + "/cpufreq/boost")
    if no_turbo is not None:
        turbo = no_turbo == "0"
    elif boost is not None:
        turbo = boost == "1"
    out["turbo_enabled"] = turbo
    mem, _ = read("/proc/meminfo")
    m = re.search(r"^MemTotal:\s+(\d+) kB", mem or "", re.M)
    out["memory_total_bytes"] = or_unavailable(int(m.group(1)) * 1024 if m else None, "no MemTotal in /proc/meminfo")
    return out


def power_section():
    out = common.ok()
    ac = None
    for p in glob.glob("/sys/class/power_supply/*/online"):
        t, _ = read(p)
        if t is not None and (os.path.basename(os.path.dirname(p)).startswith(("AC", "ADP", "ACAD"))):
            ac = t == "1"
    out["ac_online"] = or_unavailable(ac, "no mains adapter in /sys/class/power_supply")
    prof, why = read("/sys/firmware/acpi/platform_profile")
    out["platform_profile"] = or_unavailable(prof, why)
    return out


def sysctl_section():
    out = common.ok()
    for name, path in (("perf_event_paranoid", "kernel/perf_event_paranoid"), ("rmem_max", "net/core/rmem_max"),
                       ("wmem_max", "net/core/wmem_max"), ("rmem_default", "net/core/rmem_default"),
                       ("wmem_default", "net/core/wmem_default"), ("netdev_max_backlog", "net/core/netdev_max_backlog")):
        v, why = common.read_int("/proc/sys/" + path)
        out[name] = or_unavailable(v, why)
    return out


def interface_section(name):
    out = common.ok()
    mtu, why = common.read_int("/sys/class/net/%s/mtu" % name)
    out["mtu"] = or_unavailable(mtu, why)
    tx, _ = common.read_int("/sys/class/net/%s/tx_queue_len" % name)
    out["tx_queue_len"] = or_unavailable(tx, "no tx_queue_len")
    text, why = run(["tc", "qdisc", "show", "dev", name])
    if text is not None:
        m = re.match(r"qdisc (\S+)", text.strip())
        out["qdisc"] = m.group(1) if m else common.unavailable("tc printed no qdisc")
    else:
        out["qdisc"] = common.unavailable(why)
    text, why = run(["ethtool", "-k", name])
    if text is not None:
        flags = {}
        for line in text.splitlines():
            k, _, v = line.partition(":")
            if k.strip() in OFFLOADS:
                flags[k.strip()] = v.strip().split()[0] if v.strip() else ""
        out["offloads"] = flags
    else:
        out["offloads"] = common.unavailable(why)
    drv, why_drv = run(["ethtool", "-i", name])
    if drv is not None:
        m = re.search(r"^driver:\s*(\S+)", drv, re.M)
        out["driver"] = m.group(1) if m else common.unavailable("ethtool printed no driver")
    else:
        out["driver"] = common.unavailable(why_drv)
    return out


def build_section(build_dir):
    if not build_dir:
        return common.unavailable("no build directory given")
    opts, why = common.read_text(os.path.join(build_dir, "meson-info", "intro-buildoptions.json"))
    if opts is None:
        return common.unavailable(why)
    build_dir = os.path.abspath(build_dir)
    out = common.ok(directory=build_dir)
    by_name = {o["name"]: o["value"] for o in json.loads(opts)}
    out["options"] = {n: by_name[n] for n in BUILD_OPTIONS if n in by_name}
    cc, _ = common.read_text(os.path.join(build_dir, "compile_commands.json"))
    flags = common.unavailable("no compile_commands.json")
    if cc:
        for e in json.loads(cc):
            if e["file"].endswith("src/mdp/context.cc"):
                toks = e["command"].split()
                if os.path.basename(toks[0]) == "ccache":
                    toks = toks[1:]
                flags = {"compiler": toks[0], "flags": [t for t in toks[1:] if re.match(r"-(O\d|Os|g\d?|std=|f|m[a-z]|D|pthread)", t)]}
                break
        else:
            flags = common.unavailable("src/mdp/context.cc is not in compile_commands.json")
    out["library_compile"] = flags
    if isinstance(flags, dict) and "compiler" in flags:
        v, _ = run([flags["compiler"], "--version"])
        flags["compiler_version"] = v.splitlines()[0] if v else common.unavailable("compiler --version failed")
    return out


def git_section(repo=REPO):
    head, why = run(["git", "rev-parse", "HEAD"], cwd=repo)
    if head is None:
        return common.unavailable(why)
    st, why = run(["git", "status", "--porcelain", "--untracked-files=no"], cwd=repo)
    return common.ok(commit=head.strip(), dirty=or_unavailable(None if st is None else bool(st.strip()), why))


def label(fp):
    power, cpu = fp["power"], fp["cpu"]
    ac, prof = power.get("ac_online"), power.get("platform_profile")
    gov = ",".join(sorted(cpu["governor"])) if isinstance(cpu["governor"], dict) and "available" not in cpu["governor"] else "unknown"
    ready = ac is True and prof == "performance"
    if ready:
        return "measurement host: AC power, profile=performance, governor=%s" % gov
    return "orientation only: profile=%s, ac=%s, governor=%s" % (
        prof if isinstance(prof, str) else "unknown", ac if isinstance(ac, bool) else "unknown", gov)


def scrub(obj, replacements):
    """Replace host and user identifying strings, longest first."""
    if isinstance(obj, str):
        for old, new in replacements:
            obj = obj.replace(old, new)
        return obj
    if isinstance(obj, dict):
        return {scrub(k, replacements): scrub(v, replacements) for k, v in obj.items()}
    if isinstance(obj, list):
        return [scrub(v, replacements) for v in obj]
    return obj


def fingerprint(build_dir=None, interfaces=("lo",), tools=None, repo=REPO):
    u = platform.uname()
    fp = {
        "fingerprint_version": common.VERSION,
        "kernel": {"release": u.release, "version": u.version, "machine": u.machine},
        "cpu": cpu_section(),
        "power": power_section(),
        "sysctl": sysctl_section(),
        "interfaces": {n: interface_section(n) for n in interfaces},
        "build": build_section(build_dir),
        "git": git_section(repo),
        "python": platform.python_version(),
    }
    if tools:
        fp["tools"] = dict(tools)
    fp["label"] = label(fp)
    repl = [(REPO, "<repo>"), (os.path.expanduser("~"), "~")]
    host = socket.gethostname()
    if host:
        repl.append((host, "<host>"))
    repl.sort(key=lambda r: -len(r[0]))
    if build_dir:
        repl.append((os.path.abspath(build_dir), "<build>"))
        repl.sort(key=lambda r: -len(r[0]))
    return scrub(fp, repl)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--build-dir", default=os.path.join(REPO, "build") if os.path.isdir(os.path.join(REPO, "build")) else None)
    ap.add_argument("--interface", action="append", default=None)
    ap.add_argument("--out")
    a = ap.parse_args()
    fp = fingerprint(a.build_dir, tuple(a.interface or ["lo"]))
    text = json.dumps(fp, indent=2, sort_keys=False) + "\n"
    if a.out:
        with open(a.out, "w") as f:
            f.write(text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
