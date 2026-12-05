#!/usr/bin/env python3
"""F-053, the kernel's side: one process, one moment, the resident size read from the two files the two tools read. The peer reads /proc/self/statm;
the collectors read VmRSS and VmHWM of /proc/<pid>/status. A process whose pages were first touched by threads on many CPUs is read higher by statm
than by status (the kernel keeps the counts per CPU and folds them in batches; the two files add them up differently). Prints the figures; they vary by host
and run, so no expected.txt: run it a few times (python3 tools/witnesses/F-053/probe.py [pages per thread])."""
import mmap
import os
import sys
import threading


def status():
    d = {}
    for line in open("/proc/self/status"):
        if line.startswith(("VmRSS", "VmHWM")):
            k, v = line.split(":")
            d[k] = int(v.split()[0]) * 1024
    return d


pages = int(sys.argv[1]) if len(sys.argv) > 1 else 31
keep = []


def work(cpu):
    os.sched_setaffinity(0, {cpu})
    m = mmap.mmap(-1, 4096 * pages)
    for i in range(0, len(m), 4096):
        m[i] = 1
    keep.append(m)


threads = [threading.Thread(target=work, args=(c,)) for c in sorted(os.sched_getaffinity(0))[:24]]
for t in threads:
    t.start()
for t in threads:
    t.join()
s = status()
statm = int(open("/proc/self/statm").read().split()[1]) * 4096
print("CPUs online %d; statm resident %d; status VmRSS %d, VmHWM %d; statm - VmHWM = %d bytes (%d pages)" % (
    os.cpu_count(), statm, s["VmRSS"], s["VmHWM"], statm - s["VmHWM"], (statm - s["VmHWM"]) // 4096))
