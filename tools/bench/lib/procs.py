"""The processes of a run: started pinned, watched, and killed on any error.

Every child is started in its own session behind `setpriv --pdeathsig KILL` (the kernel kills it when the runner dies, also
by SIGKILL), then `taskset -c CPUS` (the CPU budget), and for a network namespace `ip netns exec`. The runner kills every
live child from its signal handlers and from a `finally`: a failed run leaves no process behind. All children are started
from the main thread (the parent-death signal belongs to the thread that started the child).
"""
import os
import shutil
import signal
import subprocess
import threading
import time

LIVE = []  # every Child that may still run


class StartError(Exception):
    pass


def prefix(cpus, namespace=None, line_buffered=False):
    """The words that go before a program's argv."""
    for tool in ("setpriv", "taskset"):
        if shutil.which(tool) is None:
            raise StartError("%s is not installed (util-linux): the runner pins and cleans up with it" % tool)
    out = ["setpriv", "--pdeathsig", "KILL"]
    if namespace:
        out += ["ip", "netns", "exec", namespace]
    out += ["taskset", "-c", cpus]
    if line_buffered:
        if shutil.which("stdbuf") is None:
            raise StartError("stdbuf is not installed (coreutils): the original's output is read through it")
        out += ["stdbuf", "-oL"]
    return out


class Child:
    def __init__(self, name, argv, log_path, pre, env=None, hold=False, cwd=None):
        self.name, self.argv, self.pre = name, list(argv), list(pre)
        self.hold = hold
        self.holding = threading.Event()
        self.attached = None
        self.killed = False
        self.log_path = log_path
        self.lines = []
        self._log = open(log_path, "w")
        full = self.pre + self.argv
        try:
            self.p = subprocess.Popen(full, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                      errors="replace", start_new_session=True, env=env, cwd=cwd)
        except OSError as e:
            self._log.close()
            raise StartError("%s: cannot start %s: %s" % (name, full[len(self.pre)] if len(full) > len(self.pre) else full, e))
        self.pid = self.p.pid
        LIVE.append(self)
        self._reader = threading.Thread(target=self._read, name="read-" + name, daemon=True)
        self._reader.start()

    def _read(self):
        try:
            for line in self.p.stdout:
                self.lines.append(line)
                self._log.write(line)
                self._log.flush()
                if line.strip() == "holding":
                    self.holding.set()
        except (OSError, ValueError):
            pass

    def poll(self):
        return self.p.poll()

    def release(self):
        """A process that holds at the end waits for its standard input to close."""
        try:
            self.p.stdin.close()
        except OSError:
            pass

    def wait(self, timeout=None):
        try:
            self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            return None
        self._reader.join(2)
        self.close()
        return self.p.returncode

    def kill(self, sig=signal.SIGKILL):
        self.killed = True
        if self.p.poll() is None:
            try:
                os.killpg(self.pid, sig)
            except (ProcessLookupError, PermissionError):
                pass

    def stop_sampler(self):
        if self.attached is not None:
            self.attached.sampler.stop()

    def stop_collectors(self):
        a = self.attached
        if a is not None:
            try:
                a.sampler.stop()
            except Exception:  # a collector that cannot stop must not keep a process alive
                pass
            if a.perf is not None:
                try:
                    a.perf.finish()
                except Exception:
                    pass

    def close(self):
        try:
            self._log.close()
        except OSError:
            pass
        if self in LIVE and self.p.poll() is not None:
            LIVE.remove(self)


def kill_all(grace=1.0):
    """Kills every live child (SIGTERM, then SIGKILL after `grace`) and waits for it. Idempotent."""
    live = list(LIVE)
    for c in live:
        c.kill(signal.SIGTERM)
    end = time.monotonic() + grace
    while time.monotonic() < end and any(c.p.poll() is None for c in live):
        time.sleep(0.02)
    for c in live:
        c.kill(signal.SIGKILL)
    for c in live:
        c.stop_collectors()
        try:
            c.p.wait(5)
        except subprocess.TimeoutExpired:
            pass
        c.close()
        if c in LIVE:
            LIVE.remove(c)
    return len(live)


def install_signal_handlers(on_signal):
    """SIGINT and SIGTERM: `on_signal(name)` (it should raise to unwind), then the caller's `finally` kills the children."""
    def handler(signum, _frame):
        kill_all(0.5)
        on_signal(signal.Signals(signum).name)
    for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(s, handler)


def descendants(pid):
    """Pids of every descendant of `pid` (from /proc), for the drivers that start programs of their own (iperf)."""
    kids = {}
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            with open("/proc/%s/stat" % d) as f:
                ppid = int(f.read().rsplit(")", 1)[1].split()[1])
        except (OSError, ValueError, IndexError):
            continue
        kids.setdefault(ppid, []).append(int(d))
    out, todo = [], [pid]
    while todo:
        for k in kids.get(todo.pop(), []):
            out.append(k)
            todo.append(k)
    return out
