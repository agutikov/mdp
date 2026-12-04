#!/usr/bin/env python3
"""eviction_probe.py [--peers 1,8,64] [--timeout 1s] [--linger 12s]: what the peer table of a responder does when its peers fall silent, as Markdown.

N requesters (`mdp_peer`, 4 KiB request/response, 4 open, 2 s) call one responder whose library is configured with
`peer_heartbeat_timeout=TIMEOUT` (the key's default is 10 s; shortened so that a probe fits in seconds) and which lingers LINGER after its last source
ended (a peer is evicted once it is silent for the timeout and holds nothing it still owes, so a short linger sees none evicted: LINGER is to be longer than the library's retention of delivered messages). The requesters exit when their 2 s are over. The responder's summary says how many peers its table listed at most (the verdict series) and at the
end, and how many it evicted (`peers_evicted`). Every process is pinned to the CPUs given (`--cpus`, default 0,2,4,6,8,10,12,14) with `taskset`, as the
runner does; nothing is written outside the folder given by `--out` (default a temporary folder). A probe, not a measurement: it counts, it reads no clock.

    python3 tools/bench/eviction_probe.py --peers 1,8,64
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def run_point(peer, n, cpus, timeout, linger, out):
    port = free_port()
    common = ["taskset", "-c", cpus, peer, "--log-level", "warn", "--quiet", "--block-size", "4KiB", "--pattern", "reqresp"]
    cfg = "checksum=off;peer_heartbeat_timeout=%s" % timeout
    resp = common + ["--listen", "127.0.0.1:%d" % port, "--json", os.path.join(out, "resp.json"), "--verdicts", os.path.join(out, "resp.verdicts.json"),
                     "--config", cfg, "--expect-sources", str(n), "--linger", linger]
    procs = [subprocess.Popen(resp, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)]
    time.sleep(0.5)
    for i in range(n):
        req = common + ["--listen", "127.0.0.1:%d" % free_port(), "--json", os.path.join(out, "req%d.json" % i), "--config", "checksum=off",
                        "--size", "4096", "--duration", "2s", "--outstanding", "4", "--dest", "127.0.0.1:%d" % port, "--seed", str(i + 1)]
        procs.append(subprocess.Popen(req, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    rc = [p.wait(timeout=120) for p in procs]
    with open(os.path.join(out, "resp.json")) as f:
        s = json.load(f)
    with open(os.path.join(out, "resp.verdicts.json")) as f:
        v = json.load(f)
    series = v["evidence"]["series"]
    peak = max((x.get("peers", 0) for x in series), default=0)
    return {"peers": n, "peak": peak, "end": s["stats"]["peer_count"], "evicted": s["stats"]["counters"].get("peers_evicted"),
            "responses": s.get("responses_sent"), "exit": rc}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--peers", default="1,8,64")
    ap.add_argument("--timeout", default="1s", help="peer_heartbeat_timeout of the responder")
    ap.add_argument("--linger", default="12s", help="how long the responder keeps running after its sources ended")
    ap.add_argument("--cpus", default="0,2,4,6,8,10,12,14")
    ap.add_argument("--mdp-peer", default=os.path.join(ROOT, "build", "bench-release", "src", "peer", "mdp_peer"))
    ap.add_argument("--out", help="folder for the outputs (default: a temporary one, removed)")
    a = ap.parse_args(argv)
    if not os.path.exists(a.mdp_peer):
        print("eviction_probe.py: no mdp_peer at %s (tools/bench_build.sh builds it)" % a.mdp_peer, file=sys.stderr)
        return 2
    out = a.out or tempfile.mkdtemp(prefix="eviction_probe_")
    print("| requesters | peers listed at most | peers listed at the end | peers evicted | responses sent | every process exited 0 |")
    print("| --- | --- | --- | --- | --- | --- |")
    for n in [int(x) for x in a.peers.split(",")]:
        d = os.path.join(out, "n%d" % n)
        os.makedirs(d, exist_ok=True)
        r = run_point(a.mdp_peer, n, a.cpus, a.timeout, a.linger, d)
        print("| %d | %d | %d | %s | %s | %s |" % (r["peers"], r["peak"], r["end"], r["evicted"], r["responses"], "yes" if not any(r["exit"]) else "NO: %s" % r["exit"]))
    if not a.out:
        shutil.rmtree(out, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
