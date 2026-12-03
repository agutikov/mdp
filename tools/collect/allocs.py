"""Allocation counts of a process, from the preloadable counter of a `-Dcount_allocs=true` build.

The counter (tests/collect/count_allocs_preload.cc, built as libmdp_count_allocs.so) replaces operator new in the
process it is preloaded into, and writes the calls and requested bytes to a file at exit. It counts every operator new
of the process: the library's and mdp_peer's together. A release build has no such counter: without the library the
figures are unavailable.
"""
import os

import common

LIB_NAME = "libmdp_count_allocs.so"
ENV_FILE = "MDP_COUNT_ALLOCS_FILE"


def find_lib(build_dir):
    """The counter library of a build directory, or None."""
    for root, _, files in os.walk(build_dir):
        if LIB_NAME in files:
            return os.path.join(root, LIB_NAME)
    return None


def preload_env(lib, counts_file, env=None):
    """The environment that makes a process count its allocations into counts_file."""
    env = dict(os.environ if env is None else env)
    old = env.get("LD_PRELOAD")
    env["LD_PRELOAD"] = lib + (" " + old if old else "")
    env[ENV_FILE] = counts_file
    return env


def read_counts(path):
    """{"allocations", "allocated_bytes", "deallocations"} of a counts file, or unavailable (the process did not exit)."""
    text, why = common.read_text(path)
    if text is None:
        return common.unavailable("no counts file (the process did not exit normally, or the counter is not preloaded): " + why)
    out = {}
    for line in text.splitlines():
        k, _, v = line.partition(" ")
        if v.isdigit():
            out[k] = int(v)
    if "allocations" not in out or "allocated_bytes" not in out:
        return common.unavailable("counts file %s is incomplete" % path)
    return common.ok(allocations=out["allocations"], allocated_bytes=out["allocated_bytes"],
                     deallocations=out.get("deallocations", 0))


def per_message(counts, messages):
    """Allocations and bytes per message over the whole life of the process (start-up and shutdown included)."""
    if not counts.get("available"):
        return counts
    if messages <= 0:
        return common.unavailable("no messages")
    return common.ok(allocations_per_message=counts["allocations"] / messages,
                     allocated_bytes_per_message=counts["allocated_bytes"] / messages,
                     messages=messages, basis="process life, set-up included")


def marginal(small, small_messages, large, large_messages):
    """Allocations and bytes per message from two runs of different length: the start-up cost cancels."""
    if not (small.get("available") and large.get("available")):
        return common.unavailable("a run has no counts")
    d = large_messages - small_messages
    if d <= 0:
        return common.unavailable("the runs do not differ in length")
    return common.ok(allocations_per_message=(large["allocations"] - small["allocations"]) / d,
                     allocated_bytes_per_message=(large["allocated_bytes"] - small["allocated_bytes"]) / d,
                     messages=d, basis="difference of two runs")
