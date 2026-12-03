"""Process and thread figures from /proc/<pid>: CPU time per thread, resident memory, context switches, faults.

CPU times are in clock ticks (`SC_CLK_TCK`, normally 100: 10 ms resolution). Nothing here writes.
"""
import os

import common

TICK = os.sysconf("SC_CLK_TCK")
PAGE = os.sysconf("SC_PAGE_SIZE")


def parse_stat(text):
    """Fields of /proc/<pid>/stat and /proc/<pid>/task/<tid>/stat that the collectors use.

    The name is in parentheses and may hold spaces and parentheses, so the fields are counted from the last ')'.
    """
    i, j = text.index("("), text.rindex(")")
    rest = text[j + 2:].split()  # rest[0] is field 3 (state)

    def f(n):
        return rest[n - 3]

    return {
        "name": text[i + 1:j],
        "state": f(3),
        "minor_faults": int(f(10)),
        "major_faults": int(f(12)),
        "user_s": int(f(14)) / TICK,
        "system_s": int(f(15)) / TICK,
        "last_cpu": int(f(39)) if len(rest) > 39 - 3 else None,
    }


def parse_status(text):
    """Key: value lines of /proc/<pid>/status; memory sizes (kB) in bytes."""
    out = {}
    for line in text.splitlines():
        k, _, v = line.partition(":")
        v = v.strip()
        if v.endswith(" kB"):
            out[k] = int(v[:-3]) * 1024
        elif v.isdigit():
            out[k] = int(v)
        else:
            out[k] = v
    return out


def read_thread(pid, tid):
    """One thread: name, CPU, faults, context switches; None when the thread is gone."""
    base = "/proc/%d/task/%s/" % (pid, tid)
    st, _ = common.read_text(base + "stat")
    ss, _ = common.read_text(base + "status")
    if st is None or ss is None:
        return None
    try:
        d = parse_stat(st)
        s = parse_status(ss)
    except (ValueError, IndexError):
        return None
    d["tid"] = int(tid)
    d["cpu_s"] = d["user_s"] + d["system_s"]
    d["voluntary_ctxt_switches"] = s.get("voluntary_ctxt_switches", 0)
    d["involuntary_ctxt_switches"] = s.get("nonvoluntary_ctxt_switches", 0)
    return d


def read_threads(pid):
    """Every thread of a process, or (None, reason)."""
    try:
        tids = os.listdir("/proc/%d/task" % pid)
    except OSError as e:
        return None, "/proc/%d/task: %s" % (pid, e.strerror or e)
    out = [t for t in (read_thread(pid, tid) for tid in tids) if t]
    return out, None


def read_process(pid):
    """Process-wide CPU (every thread that ever ran, dead ones included), faults and memory; (None, reason) if gone."""
    st, why = common.read_text("/proc/%d/stat" % pid)
    if st is None:
        return None, why
    try:
        d = parse_stat(st)
    except (ValueError, IndexError):
        return None, "/proc/%d/stat: unreadable" % pid
    ss, _ = common.read_text("/proc/%d/status" % pid)
    s = parse_status(ss) if ss else {}
    d["cpu_s"] = d["user_s"] + d["system_s"]
    # a zombie, or a kernel thread, has no memory lines: the figure is unavailable, not 0
    d["rss_bytes"] = s.get("VmRSS")
    d["rss_peak_bytes"] = s.get("VmHWM")
    d["rss_anon_bytes"] = s.get("RssAnon")
    d["rss_file_bytes"] = s.get("RssFile")
    d["rss_shmem_bytes"] = s.get("RssShmem")
    d["thread_count"] = s.get("Threads")
    return d, None


def host_context_switches():
    """The host's total context switches (the `ctxt` line of /proc/stat), or (None, reason)."""
    text, why = common.read_text("/proc/stat")
    if text is None:
        return None, why
    for line in text.splitlines():
        if line.startswith("ctxt "):
            return int(line.split()[1]), None
    return None, "/proc/stat has no ctxt line"
