"""The collectors, joined: attach to a process, take host counters around a run, merge into the run summary.

    c = collect.Attached(pid)                     # per-thread CPU, memory, context switches, socket drops, perf
    w = kernelnet.HostWindow(); w.start()         # before the processes are launched
    ...                                           # the run
    doc = c.finish(summary, csv_rows, w.stop())   # the `collectors` document of this process
    merged = collect.merge(summary, doc)          # the peer's summary plus the key "collectors"

Every figure is a number or `{"available": false, "reason": ...}`. A source that is missing (no perf, no ss, a
permission) never turns into a 0. The merged document is not part of the peer's own summary schema.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import allocs  # noqa: E402
import common  # noqa: E402
import derived  # noqa: E402
import perfstat  # noqa: E402
import sampler  # noqa: E402
import series  # noqa: E402


class Attached:
    """Collectors attached to one running process (a child of the caller, or any pid of the same user)."""

    def __init__(self, pid, interval=0.05, perf=True, allocs_file=None):
        self.pid = pid
        self.allocs_file = allocs_file
        self.sampler = sampler.Sampler(pid, interval)  # first: its clock starts as close to the process's start as it can
        self.perf = perfstat.PerfStat(pid) if perf else None

    def finish(self, summary, csv_rows, host):
        """Stop sampling (the process has exited) and build the collectors document."""
        sections = self.sampler.stop()
        perf = self.perf.finish() if self.perf else common.unavailable("not asked for")
        doc = {"collectors_version": common.VERSION}
        doc.update(sections)
        doc["kernel"] = host
        doc["perf"] = perf
        if self.allocs_file:
            counts = allocs.read_counts(self.allocs_file)
            msgs, _ = derived.messages_of(summary)
            if counts["available"] and msgs > 0:
                per = allocs.per_message(counts, msgs)
                counts.update({k: v for k, v in per.items() if k != "available"})
            doc["allocations"] = counts
        else:
            doc["allocations"] = common.unavailable("not a -Dcount_allocs=true build run with the counter preloaded")
        doc["stability"] = series.stability(csv_rows) if csv_rows else common.unavailable("no time series")
        doc["derived"] = derived.derive(summary, perf)
        return doc


def merge(summary, doc):
    """The peer's summary with the collectors document under "collectors"."""
    out = dict(summary)
    out["collectors"] = doc
    return out
