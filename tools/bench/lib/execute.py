"""One run: filling in the plan, starting the processes pinned, the drivers, collecting, the run record.

A run is a plan of tools/bench/plan.py (processes with command lines whose placeholders are filled here). The steps:
the processes are started in plan order (responders first), each with its collectors attached; the drivers act at their
times (restart); the run ends when every process has exited (or holds, for the baselines that hold their last sample); the
collectors take their last sample, the processes are released, the run record is built from what they wrote (run_record.py,
verdicts by `mdp_peer --evaluate`) and validated (validate_run.py). Any error kills every child.
"""
import json
import os
import re
import signal
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.dirname(HERE)
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
for p in (BENCH, os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "collect")):
    if p not in sys.path:
        sys.path.insert(0, p)
import collect  # noqa: E402
import fingerprint  # noqa: E402
import kernelnet  # noqa: E402
import run_record  # noqa: E402
import validate_run  # noqa: E402
from lib import hostenv, procs  # noqa: E402

LOCAL = "127.0.0.1"
NS_ADDR = {"mdp-a": "10.78.0.1", "mdp-b": "10.78.0.2"}
NATIVE = ("tcp_framed", "udp_mmsg")
PLACEHOLDER = re.compile(r"\{(mdp_peer|tcp_framed|udp_mmsg|original_peer|out|listen|addr|port|reference_rate|rate_mps|rate_bps)(?::([^{}]*))?\}")
RESTART_SETTLE_S = 2.0  # how long a restarted process may run alone before it is stopped
SANITIZER_SLACK = "512MiB"  # --rss-slack of a sanitizer build: the shadow memory and the quarantine count as resident


class RunError(Exception):
    """The run could not be completed (a process died, timed out, the record did not validate)."""


class Refused(Exception):
    """The run is not started, and why."""


def jsonable(x):
    return list(x) if isinstance(x, tuple) else x


# ------------------------------------------------------------------------------------------------------------ binaries

def build_dir_of(ctx, buildtype):
    return ctx.build_dir or os.path.join(ROOT, "build", "bench-" + buildtype)


def sanitized(value):
    """meson's b_sanitize: the text `none`, or a list that is empty when there is no sanitizer."""
    return bool(value) and value != "none"


def sanitizer_build(peer):
    """True when the mdp_peer at `peer` was built with a sanitizer (read from its meson build directory)."""
    d = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(peer))))
    try:
        with open(os.path.join(d, "meson-info", "intro-buildoptions.json")) as f:
            for o in json.load(f):
                if o["name"] == "b_sanitize":
                    return sanitized(o["value"])
    except (OSError, ValueError):
        pass
    return False


def binaries(ctx, run):
    """{placeholder: path} of the programs a run needs; Refused when one is missing."""
    bt = run["params"]["buildtype"]
    bd = build_dir_of(ctx, bt)
    out = {}
    out["mdp_peer"] = ctx.peer or os.path.join(bd, "src", "peer", "mdp_peer")
    for exe in NATIVE:
        out[exe] = os.path.join(ctx.bench_dir or os.path.join(bd, "tools", "bench"), exe)
    if run["variant"] == "original":
        out["original_peer"] = ctx.original_peer or ctx.build_original(bt)
    need = {"original": ["original_peer"], "tcp_framed": ["tcp_framed", "mdp_peer"], "udp_mmsg": ["udp_mmsg", "mdp_peer"],
            "udp_raw": ["udp_mmsg", "mdp_peer"]}.get(run["variant"], ["mdp_peer"])
    if ctx.no_record:
        need = [n for n in need if n != "mdp_peer" or run["variant"] in ("unoptimized", "optimized")]
    for n in need:
        if not out.get(n) or not os.access(out[n], os.X_OK):
            raise Refused("%s is not built (%s)" % (n, out.get(n)))
    return out


# ------------------------------------------------------------------------------------------------------------- filling

def free_ports(n):
    """n distinct ports free on the loopback for both UDP and TCP."""
    held, ports = [], []
    while len(ports) < n:
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u.bind((LOCAL, 0))
        port = u.getsockname()[1]
        t = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            t.bind((LOCAL, port))
        except OSError:
            u.close()
            t.close()
            continue
        held += [u, t]
        ports.append(port)
    for s in held:
        s.close()
    return ports


class Endpoints:
    """Addresses and ports of the processes of a run: {listen:NAME}, {addr:NAME}, {port:NAME}."""

    def __init__(self, procs_plan, netns):
        names = [p["name"] for p in procs_plan]
        ports = [20000 + 7 * i for i in range(len(names))] if netns else free_ports(len(names))
        self.port = dict(zip(names, ports))
        self.host = {p["name"]: NS_ADDR.get(p.get("namespace"), LOCAL) for p in procs_plan}

    def addr(self, name):
        return "%s:%d" % (self.host[name], self.port[name])


def fill(arg, values):
    def sub(m):
        kind, param = m.group(1), m.group(2)
        if kind in values["bin"]:
            return values["bin"][kind]
        if kind == "out":
            return values["out"]
        if kind in ("listen", "addr"):
            return values["ep"].addr(param)
        if kind == "port":
            return str(values["ep"].port[param])
        ref = values.get("ref")
        if ref is None:
            raise RunError("the plan needs the calibrated maximum rate (%s) and there is none" % m.group(0))
        if kind == "reference_rate":
            return "%dmsg/s" % round(ref)
        pct = float(param)
        if kind == "rate_mps":
            return "%d" % max(1, round(ref * pct / 100))
        return "%g" % (ref * values["size"] * 8 * pct / 100)  # rate_bps
    return PLACEHOLDER.sub(sub, arg)


def referenced_later(procs_plan, i):
    name = procs_plan[i]["name"]
    pat = ("{addr:%s}" % name, "{port:%s}" % name)
    return any(any(t in a for t in pat) for later in procs_plan[i + 1:] for a in later["argv"])


def bound_ports():
    out = set()
    for f in ("udp", "udp6", "tcp", "tcp6"):
        try:
            with open("/proc/net/" + f) as fh:
                next(fh)
                for line in fh:
                    out.add(int(line.split()[1].rsplit(":", 1)[1], 16))
        except (OSError, ValueError, IndexError):
            pass
    return out


# -------------------------------------------------------------------------------------------------------- the processes

class Execution:
    """The processes of one run (or calibration), started, watched and collected."""

    def __init__(self, ctx, run, procs_plan, out, ref=None, collectors=True, drivers=()):
        self.ctx, self.run, self.plan, self.out = ctx, run, procs_plan, out
        self.collectors = collectors and not ctx.no_record
        self.drivers = list(drivers)
        self.children = {}
        self.exit_codes = {}
        self.notes = []
        self.window = None
        self.placement = {}
        p = run["params"]
        self.values = {"bin": binaries(ctx, run), "out": out, "ref": ref, "size": int(p["size"]) if isinstance(p["size"], (int, float)) else 0}
        self.netns = run["environment"]["kind"] == "netns"
        self.cpus = ctx.cpu_text
        self.perf = "perf" in (run["collectors"] or [])
        self.restarts = []

    # -- starting
    def argv_of(self, pr):
        argv = [fill(a, self.values) for a in pr["argv"]]
        exe = os.path.basename(argv[0])
        if exe in NATIVE:
            argv.insert(1, "--hold")  # keeps the process alive at the end so that the collectors take the last sample of it
        elif self.values["bin"]["mdp_peer"] == argv[0] and sanitizer_build(argv[0]):
            argv += ["--rss-slack", SANITIZER_SLACK]
        return argv

    def start(self, i, name_suffix=""):
        pr = self.plan[i]
        argv = self.argv_of(pr)
        exe = os.path.basename(argv[0])
        pre = procs.prefix(self.cpus, pr.get("namespace"), line_buffered=(self.run["variant"] == "original"))
        env = None
        if exe == "iperf.py" or argv[0].endswith("iperf.py"):
            argv = [sys.executable] + argv
            env = dict(os.environ, MDP_PEER=self.values["bin"]["mdp_peer"])
        child = procs.Child(pr["name"], argv, os.path.join(self.out, "%s%s.log" % (pr["name"], name_suffix)), pre, env=env, hold=exe in NATIVE, cwd=ROOT)
        child.plan_index = i
        child.has_output = "--json" in argv and not self.ctx.no_record
        if self.collectors and child.has_output:
            child.attached = collect.Attached(child.pid, perf=self.perf)
        self.children[pr["name"]] = child
        return child

    def wait_port(self, child, name, timeout=15.0):
        if self.netns:
            time.sleep(0.5)
            return
        port = int(self.values["ep"].port[name])
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if child.poll() is not None:
                raise RunError("%s exited with status %s before it opened its port: %s" % (name, child.poll(), "".join(child.lines[-3:]).strip()))
            if port in bound_ports():
                return
            time.sleep(0.02)
        raise RunError("%s did not open port %d within %gs" % (name, port, timeout))

    def start_all(self):
        self.values["ep"] = Endpoints(self.plan, self.netns)
        if self.collectors:
            self.window = kernelnet.HostWindow()
            self.window.start()
        for i, pr in enumerate(self.plan):
            child = self.start(i)
            if i == 0 and self.collectors and self.netns:
                self.window = kernelnet.HostWindow(pid=child.pid)
                self.window.start()
            if referenced_later(self.plan, i):
                self.wait_port(child, pr["name"])
        self.t0 = time.monotonic()
        for name, c in self.children.items():
            self.settle(c)
            self.placement[name] = hostenv.placement(c.pid)

    def settle(self, child, timeout=3.0):
        """Waits until the process has become the program itself (setpriv, ip and taskset exec into it): only then is its
        affinity the one the run asked for."""
        end = time.monotonic() + timeout
        while time.monotonic() < end and child.poll() is None:
            comm = hostenv.read("%s/%d/comm" % (hostenv.procroot(), child.pid))
            if comm not in ("setpriv", "taskset", "ip", "stdbuf", None):
                return
            time.sleep(0.01)

    # -- watching
    def restart_events(self):
        out = [{"at": d["after_s"], "target": d["target"], "down_s": d["down_s"]} for d in self.drivers if d["kind"] == "restart"]
        return sorted(out, key=lambda e: e["at"])

    def watch(self, limit_s, kill_at=None):
        """Waits until every process has exited (or holds); drivers act on the way. `kill_at` (seconds after the start): the
        processes are killed then and that is the end of the run (the original, which never stops by itself)."""
        events = self.restart_events()
        down = {}  # a killed process and when it starts again
        restarted, alone_since = set(), None
        deadline = self.t0 + limit_s
        while True:
            now = time.monotonic()
            el = now - self.t0
            if kill_at is not None and el >= kill_at:
                self.kill()
                return
            if events and el >= events[0]["at"]:
                e = events.pop(0)
                c = self.children[e["target"]]
                c.kill()
                c.wait(5)
                c.stop_collectors()  # after the kill: perf stat waits for its process to end
                down[e["target"]] = (now + e["down_s"], c.plan_index)
                self.restarts.append("%s killed at %.2f s, down %g s" % (e["target"], el, e["down_s"]))
            for name, (when, index) in list(down.items()):
                if now >= when:
                    del down[name]
                    self.start(index, name_suffix=".restarted")
                    restarted.add(name)
                    self.restarts[-1] += "; started again at %.2f s on the same port" % (time.monotonic() - self.t0)
            busy = bool(events or down)
            running = []
            for name, c in self.children.items():
                if name in down:
                    continue
                code = c.poll()
                if code is None:
                    if not (c.hold and c.holding.is_set()):
                        busy = True
                        running.append(name)
                    continue
                if code < 0:
                    raise RunError("%s was killed by signal %d: %s" % (name, -code, "".join(c.lines[-3:]).strip()))
                if code >= 2:  # the programs exit 0 (ok), 1 (a verdict failed: the record says which) or 2 (usage or setup error)
                    raise RunError("%s exited with status %d: %s" % (name, code, "".join(c.lines[-3:]).strip()))
                if c.has_output and not os.path.exists(c.argv[c.argv.index("--json") + 1]):
                    raise RunError("%s exited with status %d without writing its summary: %s" % (name, code, "".join(c.lines[-3:]).strip()))
            if not busy:
                return
            if restarted and not events and not down and running and set(running) <= restarted:
                # only a restarted process is left: it is a new incarnation and will not hear the end of its sources again
                alone_since = alone_since or now
                if now - alone_since >= RESTART_SETTLE_S:
                    for name in running:
                        self.children[name].kill(signal.SIGTERM)  # a receiver stopped by SIGTERM writes its summary
                    self.restarts.append("%s stopped by SIGTERM %g s after the other processes ended: a restarted process does not see the end of its sources" % (
                        ", ".join(running), RESTART_SETTLE_S))
                    restarted.clear()
            if now > deadline:
                alive = [n for n, c in self.children.items() if c.poll() is None and not (c.hold and c.holding.is_set())]
                raise RunError("timeout after %g s (duration, drain and grace): still running: %s" % (limit_s, ", ".join(alive)))
            time.sleep(0.05)

    def finish(self):
        """The last collector samples, then the processes leave (the baselines hold until their input closes)."""
        for c in self.children.values():
            if c.hold and c.holding.is_set():
                c.stop_sampler()
        for c in self.children.values():
            if c.hold:
                c.release()
        for name, c in self.children.items():
            code = c.wait(60)
            if code is None:
                raise RunError("%s did not exit after its output was written" % name)
            self.exit_codes[name] = code
        if self.window is not None:
            self.host = self.window.stop()

    def kill(self):
        for c in self.children.values():
            c.kill()
        for c in self.children.values():
            c.wait(5)


def summaries(execution):
    """{name: summary} of the processes that wrote one."""
    out = {}
    for name, c in execution.children.items():
        if c.has_output:
            path = c.argv[c.argv.index("--json") + 1]
            if os.path.exists(path):
                with open(path) as f:
                    out[name] = json.load(f)
    return out


def run_limit(run):
    extra = sum(d["down_s"] for d in run["drivers"] if d["kind"] == "restart")
    return run["duration_s"] + extra + run["_grace"]


def reference_of(execution, run, rdir):
    """The closed-loop maximum a calibration run reached: the mean rate of the load sources (messages per second)."""
    if run["variant"].startswith("iperf"):
        with open(os.path.join(rdir, "run.json")) as f:
            rec = json.load(f)
        rates = [p["summary"]["msgs_per_s"] for p in rec["peers"] if p["summary"]["role"] == "sender"]
    else:
        rates = [s["msgs_per_s"] for n, s in summaries(execution).items() if s.get("role") in ("sender", "both") and n != "xfer"]
    rates = [r for r in rates if r and r > 0]
    if not rates:
        raise RunError("the calibration run produced no rate")
    return sum(rates) / len(rates)
