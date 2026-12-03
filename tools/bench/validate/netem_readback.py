#!/usr/bin/env python3
"""netem_readback.py [--dry-run] [--losses 1,5,20] [--count N] [--rate R]: does `tc netem` loss read back as configured?

Written for the owner (root, the namespaces of tools/env/netns.sh up): the agent only runs it with --dry-run, which prints every
command it would run and reads nothing.

For each configured loss P (percent) on the sending end of the pair (device mdp-a0 in namespace mdp-a):

  1. tools/env/netem.sh --on a --loss P up, then its `check` (the parameters read back from `tc qdisc show`);
  2. the qdisc's counters from `tc -s qdisc show dev mdp-a0` before the load;
  3. N one-way datagrams (`udp_mmsg`, paced at R messages per second so that no socket buffer drops any) from mdp-a to mdp-b;
  4. the counters again, and the two receiver-side counts: the messages the sender sent and the receiver verified.

The verdicts (a binomial bound, LOSS_Z standard deviations, as the benchmark harness validation states it):

  * qdisc:   dropped / (sent + dropped) of the counters' difference is within the bound of P/100 for N' = sent + dropped packets
             (netem's loss happens when a packet is queued: `Sent` counts what left, `dropped` what loss took; a `limit`
             overflow would count as dropped too: at this rate the queue is empty, and the qdisc line says its limit);
  * receiver: 1 - verified / sent of the udp_mmsg pair is within the bound of P/100 for N = sent.

Both are statistics (netem draws with its own random state, not seeded here): with LOSS_Z = 5 a configured loss fails one check
with probability about 6e-7. Exit status: 0 every verdict passed (or --dry-run), 1 a verdict failed, 2 usage or not root.
The netem state is taken down again at the end and on any error. Nothing here changes the host outside the namespaces and the
netem qdisc of the pair.
"""
import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, HERE)
import vlib as c  # noqa: E402

LOSS_Z = 5.0
NS_A, NS_B, DEV_A = "mdp-a", "mdp-b", "mdp-a0"
IP_A, IP_B = "10.78.0.1", "10.78.0.2"
PORT = 19600
QDISC_COUNTERS = re.compile(r"Sent (\d+) bytes (\d+) pkt \(dropped (\d+),")


def parse_qdisc(text):
    """(sent packets, dropped packets) of the root netem qdisc in the text of `tc -s qdisc show dev DEV`; None when it has none."""
    root = False
    for line in text.splitlines():
        if line.startswith("qdisc "):
            root = line.startswith("qdisc netem") and " root " in line
        elif root:
            m = QDISC_COUNTERS.search(line)
            if m:
                return int(m.group(2)), int(m.group(3))
    return None


def qdisc_verdict(before, after, loss_pct):
    """(ok, N, dropped, fraction, low, high) of the difference of two counter readings against the configured loss."""
    sent, dropped = after[0] - before[0], after[1] - before[1]
    n = sent + dropped
    ok, frac, lo, hi = c.within_binomial(dropped, n, loss_pct / 100, LOSS_Z)
    return ok, n, dropped, frac, lo, hi


def receiver_verdict(sent, verified, loss_pct):
    ok, frac, lo, hi = c.within_binomial(sent - verified, sent, loss_pct / 100, LOSS_Z)
    return ok, sent, sent - verified, frac, lo, hi


class Cmd:
    def __init__(self, dry):
        self.dry = dry

    def x(self, *argv):
        print("+ " + " ".join(shlex.quote(a) for a in argv), flush=True)
        if not self.dry:
            subprocess.run(argv, check=True)

    def read(self, ns, *argv):
        """A read: printed, and run unless dry (it changes nothing)."""
        full = ["ip", "netns", "exec", ns] + list(argv)
        print("+ " + " ".join(shlex.quote(a) for a in full) + "    # read", flush=True)
        if self.dry:
            return ""
        return subprocess.run(full, check=True, capture_output=True, text=True).stdout


def netem_sh(*args):
    return ["tools/env/netem.sh"] + list(args)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    ap.add_argument("--dry-run", action="store_true", help="print every command, run nothing")
    ap.add_argument("--losses", default="1,5,20", help="configured losses in percent (default 1,5,20)")
    ap.add_argument("--count", type=int, default=200000, help="datagrams per loss (default 200000)")
    ap.add_argument("--rate", type=int, default=40000, help="messages per second (default 40000: no socket buffer drops)")
    ap.add_argument("--bench-dir", default="build/bench-release/tools/bench", help="where udp_mmsg is (relative to the repository)")
    a = ap.parse_args(argv)
    os.chdir(ROOT)  # the commands are listed with paths relative to the repository
    losses = [float(x) for x in a.losses.split(",")]
    if not a.dry_run and os.geteuid() != 0:
        print("netem_readback.py: needs root (run it with sudo), or use --dry-run to print the commands", file=sys.stderr)
        return 2
    udp = os.path.join(a.bench_dir, "udp_mmsg")
    sh = Cmd(a.dry_run)
    work = tempfile.mkdtemp(prefix="netem_readback_") if not a.dry_run else "/tmp/netem_readback_DIR"
    print("# the namespaces must be up (tools/env/netns.sh up); the pair is clean at the end (netem.sh down)")
    sh.x("tools/env/netns.sh", "check")
    failed = 0
    try:
        for i, loss in enumerate(losses):
            pct = ("%g" % loss)
            print("# --- configured loss %s %%, %d datagrams at %d msg/s" % (pct, a.count, a.rate))
            sh.x(*netem_sh("--on", "a", "--loss", pct, "up"))
            sh.x(*netem_sh("--on", "a", "--loss", pct, "check"))
            port = PORT + i
            before = sh.read(NS_A, "tc", "-s", "qdisc", "show", "dev", DEV_A)
            rx_json, tx_json = os.path.join(work, "rx%d.json" % i), os.path.join(work, "tx%d.json" % i)
            rx = ["ip", "netns", "exec", NS_B, udp, "--listen", "%s:%d" % (IP_B, port), "--expect-sources", "1", "--profile", "iops",
                  "--size", "1KiB", "--chunk", "1024", "--batch", "1", "--pattern", "uni", "--quiet", "--json", rx_json]
            tx = ["ip", "netns", "exec", NS_A, udp, "--listen", "%s:0" % IP_A, "--dest", "%s:%d" % (IP_B, port), "--profile", "iops",
                  "--size", "1KiB", "--chunk", "1024", "--batch", "1", "--pattern", "uni", "--quiet", "--count", str(a.count), "--rate",
                  str(a.rate), "--json", tx_json]
            print("+ " + " ".join(shlex.quote(x) for x in rx) + " &")
            print("+ " + " ".join(shlex.quote(x) for x in tx))
            procs = None
            if not a.dry_run:
                procs = subprocess.Popen(rx)
                import time
                time.sleep(1.0)
                subprocess.run(tx, check=False)
                procs.wait(120)
            after = sh.read(NS_A, "tc", "-s", "qdisc", "show", "dev", DEV_A)
            print("# verdicts (bound %g standard deviations of the binomial):" % LOSS_Z)
            if a.dry_run:
                print("#   qdisc:    dropped / (sent + dropped) of the counters' difference, against %s %%" % pct)
                print("#   receiver: 1 - verified / sent of the pair's summaries (%s, %s), against %s %%" % (tx_json, rx_json, pct))
                continue
            b4, af = parse_qdisc(before), parse_qdisc(after)
            if b4 is None or af is None:
                print("FAIL: no netem counters in `tc -s qdisc show dev %s`" % DEV_A)
                failed += 1
                continue
            for name, v in (("qdisc", qdisc_verdict(b4, af, loss)),):
                ok, n, k, frac, lo, hi = v
                print("%s: %s: %d of %d dropped = %.3f %% (bound %.3f .. %.3f %%) for %s %%" % ("PASS" if ok else "FAIL", name, k, n, 100 * frac, 100 * lo, 100 * hi, pct))
                failed += not ok
            with open(tx_json) as f:
                sent = json.load(f)["tx_messages"]
            with open(rx_json) as f:
                verified = json.load(f)["rx_verified"]
            ok, n, k, frac, lo, hi = receiver_verdict(sent, verified, loss)
            print("%s: receiver: %d of %d messages did not arrive = %.3f %% (bound %.3f .. %.3f %%) for %s %%" % ("PASS" if ok else "FAIL", k, n, 100 * frac, 100 * lo, 100 * hi, pct))
            failed += not ok
    finally:
        sh.x(*netem_sh("--on", "a", "down"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
