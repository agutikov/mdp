"""Samples a running process: per-thread CPU over time, resident memory, context switches, faults, socket queues.

A Sampler reads /proc/<pid> every `interval` seconds from a thread of the collector until the process is gone or
`stop()` is called. The totals are those of the last successful sample, so they trail the exit of the process by up to
one interval; a thread that lived and died between two samples is not seen. The CPU of a thread is kept after it
exits (the last value seen). Names: the library's threads are `mdp-send` and `mdp-recv`, the peer's own `peer-*`.
"""
import threading
import time

import common
import kernelnet
import procstat


class Sampler:
    def __init__(self, pid, interval=0.05, ss_every=4):
        self.pid = pid
        self.interval = interval
        self.ss_every = ss_every
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, name="collect-sampler", daemon=True)
        self.t0 = time.monotonic()
        self.series = []  # {"t_s", "cpu_s", "rss_bytes", "threads": {tid: cpu_s}}
        self.threads = {}  # tid -> last reading
        self.first_seen = {}
        self.last_seen = {}
        self.process = None  # last reading of the process
        self.rss_peak = None
        self.error = None
        self.gone = False
        self.sockets = {}  # inode -> last reading of the socket, with queue peaks
        self.socket_error = None
        self.ss = None
        self.ss_error = None
        self.sample_count = 0
        self._thread.start()

    def _run(self):
        self._sample()
        while not self.gone and not self._stop.wait(self.interval):
            self._sample()
        if not self.gone:
            self._sample()

    def _sample(self):
        t = time.monotonic() - self.t0
        proc, why = procstat.read_process(self.pid)
        if proc is None:
            self.error = why
            self.gone = True
            return
        self.process = proc
        if proc["rss_peak_bytes"] is not None:
            self.rss_peak = max(self.rss_peak or 0, proc["rss_peak_bytes"])
        threads, why = procstat.read_threads(self.pid)
        row = {"t_s": round(t, 4), "cpu_s": proc["cpu_s"], "rss_bytes": proc["rss_bytes"], "threads": {}}
        if threads is not None:
            for th in threads:
                tid = th["tid"]
                self.threads[tid] = th
                self.first_seen.setdefault(tid, t)
                self.last_seen[tid] = t
                row["threads"][str(tid)] = th["cpu_s"]
        self.series.append(row)
        self.sample_count += 1
        socks, why = kernelnet.udp_sockets(self.pid)
        if socks is None:
            self.socket_error = why
        else:
            for s in socks:
                old = self.sockets.get(s["inode"])
                s["rx_queue_peak"] = max(s["rx_queue"], old["rx_queue_peak"] if old else 0)
                s["tx_queue_peak"] = max(s["tx_queue"], old["tx_queue_peak"] if old else 0)
                # a socket that closed keeps its last drops; a drop count never goes down
                s["drops"] = max(s["drops"], old["drops"] if old else 0)
                self.sockets[s["inode"]] = s
        if self.ss_every and self.sample_count % self.ss_every == 1:
            res = kernelnet.ss_queues(self.pid)
            if res["available"]:
                prev = self.ss or {"recv_q_peak": 0, "send_q_peak": 0}
                res["recv_q_peak"] = max(res["recv_q_peak"], prev["recv_q_peak"])
                res["send_q_peak"] = max(res["send_q_peak"], prev["send_q_peak"])
                self.ss = res
            else:
                self.ss_error = res["reason"]

    def stop(self):
        """Stop sampling and return the collected figures (the `process` and `sockets` sections)."""
        self._stop.set()
        self._thread.join(timeout=5)
        return self.result()

    def result(self):
        if self.process is None:
            why = self.error or "no sample taken"
            return {"process": common.unavailable(why), "sockets": common.unavailable(why)}
        p = self.process
        observed = self.series[-1]["t_s"] if self.series else 0.0
        threads = []
        for tid in sorted(self.threads):
            th = self.threads[tid]
            entry = {
                "tid": tid,
                "name": th["name"],
                "cpu_s": th["cpu_s"],
                "user_s": th["user_s"],
                "system_s": th["system_s"],
                "voluntary_ctxt_switches": th["voluntary_ctxt_switches"],
                "involuntary_ctxt_switches": th["involuntary_ctxt_switches"],
                "minor_faults": th["minor_faults"],
                "major_faults": th["major_faults"],
                "first_seen_s": round(self.first_seen[tid], 4),
                "last_seen_s": round(self.last_seen[tid], 4),
            }
            if observed > 0:
                entry["cpu_share"] = th["cpu_s"] / observed
            threads.append(entry)
        by_name = {}
        for th in threads:
            by_name[th["name"]] = by_name.get(th["name"], 0.0) + th["cpu_s"]
        process = common.ok(
            pid=self.pid,
            interval_s=self.interval,
            samples=self.sample_count,
            observed_s=observed,
            cpu_user_s=p["user_s"],
            cpu_system_s=p["system_s"],
            cpu_s=p["cpu_s"],
            threads=threads,
            cpu_by_thread_name_s=by_name,
            voluntary_ctxt_switches=sum(t["voluntary_ctxt_switches"] for t in threads),
            involuntary_ctxt_switches=sum(t["involuntary_ctxt_switches"] for t in threads),
            minor_faults=p["minor_faults"],
            major_faults=p["major_faults"],
            series=self.series,
        )
        if p["cpu_s"] > 0 and observed > 0:
            process["cpu_share"] = p["cpu_s"] / observed
        # the memory lines vanish when the process is a zombie: keep the last figures seen, unavailable if none
        rows = [r["rss_bytes"] for r in self.series if r["rss_bytes"] is not None]
        if rows and self.rss_peak is not None:
            process["rss_bytes"] = rows[-1]
            process["rss_peak_bytes"] = self.rss_peak
        else:
            process["rss"] = common.unavailable("/proc/%d/status has no VmRSS" % self.pid)
        sockets = []
        for s in self.sockets.values():
            sockets.append({"local_port": s["local_port"], "rx_queue_peak": s["rx_queue_peak"],
                            "tx_queue_peak": s["tx_queue_peak"], "drops": s["drops"]})
        if self.socket_error and not sockets:
            socks = common.unavailable(self.socket_error)
        else:
            socks = common.ok(sockets=sockets, drops=sum(s["drops"] for s in sockets))
        if socks["available"]:  # an unavailable figure carries only its reason
            if self.ss is not None:
                socks["ss"] = common.ok(recv_q_peak=self.ss["recv_q_peak"], send_q_peak=self.ss["send_q_peak"],
                                        sockets=self.ss["sockets"])
            else:
                socks["ss"] = common.unavailable(self.ss_error or "ss was not sampled")
        return {"process": process, "sockets": socks}
