#!/usr/bin/env python3
"""Per-thread CPU from /proc: a pinned busy thread reads about a whole core, an idle one nothing.

The busy thread runs until its own CPU clock has advanced by a fixed amount (so a loaded host makes it slower, not
wrong). The assertions are on CPU times, which do not depend on how long the host took: the collected time of the
busy thread equals what the thread's own CPU clock says, within the tick of /proc; the idle thread has none. The share
of a core the busy thread got is compared only with a band that holds under load (at least 0.2, at most 1).
"""
import os
import random
import threading
import time
import unittest

import helpers  # noqa: F401
import procstat
import sampler

BUSY_CPU_S = 0.4
TICK = 1.0 / procstat.TICK


def cpu_ticks():
    """Per CPU: (busy ticks, total ticks) from /proc/stat."""
    out = {}
    with open("/proc/stat") as f:
        for line in f:
            if line.startswith("cpu") and line[3].isdigit():
                v = [int(x) for x in line.split()[1:]]
                busy = v[0] + v[1] + v[2] + v[5] + v[6] + (v[7] if len(v) > 7 else 0)
                out[int(line.split()[0][3:])] = (busy, sum(v[:8]))
    return out


def quiet_cpu():
    """A CPU of this process's affinity that was among the quietest over the last 0.1 s (random among them: parallel tests spread out)."""
    a = cpu_ticks()
    threading.Event().wait(0.1)
    b = cpu_ticks()
    allowed = [c for c in os.sched_getaffinity(0) if c in a and c in b]
    load = {c: (b[c][0] - a[c][0]) / max(1, b[c][1] - a[c][1]) for c in allowed}
    best = sorted(allowed, key=lambda c: load[c])[:max(1, len(allowed) // 4)]
    return random.choice(best)


class Sockets(unittest.TestCase):
    def test_unavailable_sockets_carry_only_their_reason(self):
        """A process without UDP sockets (a TCP program) whose sockets could not be read in the end has an unavailable
        `sockets` figure; the figure is not given an `ss` field (the record's schema allows none there)."""
        import subprocess
        import sys
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"])
        try:
            sm = sampler.Sampler(child.pid, interval=0.02)
            threading.Event().wait(0.2)
            sm.socket_error = "the sockets of the process could not be read"
            sm.sockets.clear()
            doc = sm.stop()
        finally:
            child.kill()
            child.wait()
        self.assertFalse(doc["sockets"]["available"])
        self.assertNotIn("ss", doc["sockets"])


class Threads(unittest.TestCase):
    def test_busy_pinned_and_idle(self):
        cpu = quiet_cpu()
        stop, finished = threading.Event(), threading.Event()
        state = {}

        def busy():
            os.sched_setaffinity(0, {cpu})  # pid 0: the calling thread
            state["tid"] = threading.get_native_id()
            t0 = time.monotonic()
            end = time.thread_time() + BUSY_CPU_S
            while time.thread_time() < end:
                pass
            state["wall"] = time.monotonic() - t0
            state["cpu"] = time.clock_gettime(time.CLOCK_THREAD_CPUTIME_ID)
            finished.set()
            stop.wait()  # stay alive: the CPU of a thread that has exited is not readable any more

        def idle():
            state["idle_tid"] = threading.get_native_id()
            stop.wait()

        ti, tb = threading.Thread(target=idle), threading.Thread(target=busy)
        ti.start()
        s = sampler.Sampler(os.getpid(), interval=0.02)
        ticks0 = cpu_ticks()
        tb.start()
        finished.wait()
        ticks1 = cpu_ticks()
        res = s.stop()
        stop.set()
        tb.join()
        ti.join()
        proc = res["process"]
        self.assertTrue(proc["available"])
        by_tid = {t["tid"]: t for t in proc["threads"]}
        b, i = by_tid[state["tid"]], by_tid.get(state["idle_tid"])
        # the collected time is the thread's own CPU time, to the resolution of /proc
        self.assertLessEqual(abs(b["cpu_s"] - state["cpu"]), 2 * TICK, "busy thread: collected %.3f, own clock %.3f" % (b["cpu_s"], state["cpu"]))
        self.assertGreaterEqual(b["cpu_s"], BUSY_CPU_S - 2 * TICK)
        # the idle thread has used (almost) nothing
        if i is not None:
            self.assertLessEqual(i["cpu_s"], 2 * TICK, "idle thread used %.3f s" % i["cpu_s"])
        # the share of the core: a band that holds under load; ~1 on an idle host
        share = b["cpu_s"] / state["wall"]
        print("busy thread: cpu %.3f s in %.3f s wall: share %.2f, pinned to cpu %d; idle thread cpu %.3f s" % (
            b["cpu_s"], state["wall"], share, cpu, i["cpu_s"] if i else 0.0))
        self.assertLessEqual(share, 1.0 + 2 * TICK / state["wall"])
        # Whether the host left the core to the thread is read from the core's own busy time, not from the clock: when
        # the core was busy with others, the share is not judged (loudly); when the thread had it to itself it reads
        # about all of it.
        core_busy_s = (ticks1[cpu][0] - ticks0[cpu][0]) / procstat.TICK
        if share >= 0.2:
            pass
        elif core_busy_s > 1.5 * b["cpu_s"] + 2 * TICK:
            print("NOTICE: the share of the core (%.2f) is not judged: the core ran %.2f s for others as well" % (share, core_busy_s))
        else:
            self.fail("the thread had its core to itself (busy %.2f s, thread %.2f s) and read a share of %.2f" % (
                core_busy_s, b["cpu_s"], share))
        # the process total holds both
        self.assertGreaterEqual(proc["cpu_s"] + 2 * TICK, b["cpu_s"])
        # a thread that is gone is None, not zeros
        self.assertIsNone(procstat.read_thread(os.getpid(), 2 ** 22 - 3))

    def test_pinned_thread_runs_on_its_cpu(self):
        cpu = sorted(os.sched_getaffinity(0))[0]
        out = {}
        done = threading.Event()

        def busy():
            os.sched_setaffinity(0, {cpu})
            end = time.thread_time() + 0.05
            while time.thread_time() < end:
                pass
            out["thread"] = procstat.read_thread(os.getpid(), threading.get_native_id())
            done.set()

        t = threading.Thread(target=busy)
        t.start()
        done.wait()
        t.join()
        self.assertEqual(out["thread"]["last_cpu"], cpu)

    def test_vanished_process_is_unavailable(self):
        s = sampler.Sampler(2 ** 22 + 12345, interval=0.01)
        res = s.stop()
        self.assertFalse(res["process"]["available"])
        self.assertIn("reason", res["process"])
        self.assertNotIn("cpu_s", res["process"])
        self.assertFalse(res["sockets"]["available"])

    def test_stat_parser_handles_odd_names(self):
        line = "123 (a b) c) S 1 2 3 4 5 6 7 8 9 10 250 150 0 0 20 0 1 0 100 0 0 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 5 0 0 0 0 0"
        d = procstat.parse_stat(line)
        self.assertEqual(d["name"], "a b) c")
        self.assertEqual(d["minor_faults"], 7)
        self.assertEqual(d["major_faults"], 9)
        self.assertAlmostEqual(d["user_s"], 250 / procstat.TICK)
        self.assertAlmostEqual(d["system_s"], 150 / procstat.TICK)
        self.assertEqual(d["last_cpu"], 5)


if __name__ == "__main__":
    unittest.main()
