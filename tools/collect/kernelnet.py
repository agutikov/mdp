"""Kernel and network figures: UDP and IP counters, per-socket drops and queues, softirq shares.

Sources: /proc/<pid>/net/snmp (the counters `nstat` prints as UdpInErrors, UdpRcvbufErrors, ...; read through the pid so
that a process in another network namespace is read in its own), /proc/<pid>/net/udp (drops and queues per socket),
/proc/softirqs, and the unprivileged `ss -uamn`. The host counters are those of the whole network namespace: other
traffic on the host moves them too. The drops of a socket belong to it alone.
"""
import os
import re
import subprocess

import common

UDP_FIELDS = ("InDatagrams", "NoPorts", "InErrors", "OutDatagrams", "RcvbufErrors", "SndbufErrors", "InCsumErrors",
              "MemErrors")
IP_FIELDS = ("FragOKs", "FragFails", "FragCreates", "ReasmTimeout", "ReasmReqds", "ReasmOKs", "ReasmFails")
NAMES = {  # the collected names (snake case) of the kernel's
    "InDatagrams": "in_datagrams", "NoPorts": "no_ports", "InErrors": "in_errors", "OutDatagrams": "out_datagrams",
    "RcvbufErrors": "rcvbuf_errors", "SndbufErrors": "sndbuf_errors", "InCsumErrors": "in_csum_errors",
    "MemErrors": "mem_errors", "FragOKs": "frag_oks", "FragFails": "frag_fails", "FragCreates": "frag_creates",
    "ReasmTimeout": "reasm_timeout", "ReasmReqds": "reasm_reqds", "ReasmOKs": "reasm_oks", "ReasmFails": "reasm_fails",
}


SOFTIRQ_WRAP = 1 << 32  # /proc/softirqs counts are unsigned int per CPU


def parse_snmp(text):
    """{"Udp": {name: value}, "Ip": {...}} of the text of /proc/net/snmp."""
    out = {}
    lines = text.splitlines()
    for head, vals in zip(lines[::2], lines[1::2]):
        proto, _, names = head.partition(":")
        _, _, values = vals.partition(":")
        out[proto] = {n: int(v) for n, v in zip(names.split(), values.split()) if re.fullmatch(r"-?\d+", v)}
    return out


def snmp(pid=None):
    """The counters of /proc/<pid>/net/snmp, or (None, reason)."""
    text, why = common.read_text(common.proc_root(pid) + "/net/snmp")
    if text is None:
        return None, why
    return parse_snmp(text), None


def softirqs():
    """{"NET_RX": [count of CPU 0, CPU 1, ...], ...} from /proc/softirqs, or (None, reason). The kernel's counters are 32 bits wide:
    a window is the sum of the per-CPU differences modulo 2^32, never a difference of sums (HostWindow.stop)."""
    text, why = common.read_text("/proc/softirqs")
    if text is None:
        return None, why
    out = {}
    for line in text.splitlines()[1:]:
        name, _, rest = line.partition(":")
        out[name.strip()] = [int(x) for x in rest.split()]
    return out, None


def socket_inodes(pid):
    """The inodes of the sockets a process holds, or (None, reason)."""
    base = "/proc/%d/fd" % pid
    try:
        names = os.listdir(base)
    except OSError as e:
        return None, "%s: %s" % (base, e.strerror or e)
    out = set()
    for n in names:
        try:
            link = os.readlink(base + "/" + n)
        except OSError:
            continue
        m = re.fullmatch(r"socket:\[(\d+)\]", link)
        if m:
            out.add(int(m.group(1)))
    return out, None


def parse_proc_udp(text):
    """The sockets of /proc/net/udp: local port, tx and rx queue bytes, inode and drops (the last column)."""
    out = []
    for line in text.splitlines()[1:]:
        f = line.split()
        if len(f) < 13:
            continue
        txq, rxq = f[4].split(":")
        out.append({"local_port": int(f[1].split(":")[1], 16), "tx_queue": int(txq, 16), "rx_queue": int(rxq, 16),
                    "inode": int(f[9]), "drops": int(f[12])})
    return out


def udp_sockets(pid):
    """The UDP sockets a process holds (queues, drops), or (None, reason)."""
    mine, why = socket_inodes(pid)
    if mine is None:
        return None, why
    text, why = common.read_text("/proc/%d/net/udp" % pid)
    if text is None:
        return None, why
    return [s for s in parse_proc_udp(text) if s["inode"] in mine], None


SS_MAIN = re.compile(r"^\S+\s+(\d+)\s+(\d+)\s+(\S+)\s+(\S+)\s*(.*)$")


def parse_ss(text, pid):
    """Sockets of `ss -uamnpH` that belong to a pid: Recv-Q, Send-Q, local address, buffer sizes."""
    out = []
    lines = text.splitlines()
    for i, line in enumerate(lines):
        if line[:1].isspace():
            continue
        m = SS_MAIN.match(line)
        if not m or ("pid=%d," % pid) not in m.group(5):
            continue
        entry = {"recv_q": int(m.group(1)), "send_q": int(m.group(2)), "local": m.group(3)}
        if i + 1 < len(lines) and "skmem:(" in lines[i + 1]:
            sk = dict(re.findall(r"([a-z]+)(\d+)", lines[i + 1].split("skmem:(")[1]))
            entry["receive_buffer_bytes"] = int(sk.get("rb", 0))
            entry["send_buffer_bytes"] = int(sk.get("tb", 0))
            entry["drops"] = int(sk.get("d", 0))
        out.append(entry)
    return out


def ss_queues(pid):
    """Recv-Q and Send-Q of a process's UDP sockets from `ss -uamnpH`, or unavailable with the reason."""
    tool = common.which("ss")
    if tool is None:
        return common.unavailable("ss not found in PATH")
    try:
        r = subprocess.run([tool, "-uamnpH"], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.TimeoutExpired) as e:
        return common.unavailable("ss failed: %s" % e)
    if r.returncode != 0:
        return common.unavailable("ss exited %d: %s" % (r.returncode, r.stderr.strip()[:120]))
    socks = parse_ss(r.stdout, pid)
    if not socks:
        return common.unavailable("ss lists no UDP socket of pid %d" % pid)
    return common.ok(recv_q_peak=max(s["recv_q"] for s in socks), send_q_peak=max(s["send_q"] for s in socks),
                     sockets=len(socks))


class HostWindow:
    """The change of the host's UDP/IP counters, softirq counts and context switches over a window.

    start() before the processes are launched and stop() after they exit; `pid` (optional) names whose network
    namespace is read, none: this process's.
    """

    def __init__(self, pid=None):
        self.pid = pid
        self.a = None

    def _read(self):
        s, why_snmp = snmp(self.pid)
        so, why_soft = softirqs()
        return {"snmp": s, "snmp_why": why_snmp, "soft": so, "soft_why": why_soft}

    def start(self):
        self.a = self._read()

    def stop(self):
        b = self._read()
        a = self.a
        out = {}
        if a["snmp"] is None or b["snmp"] is None:
            why = a["snmp_why"] or b["snmp_why"]
            out["udp"] = common.unavailable(why)
            out["ip"] = common.unavailable(why)
        else:
            out["udp"] = self._delta(a["snmp"], b["snmp"], "Udp", UDP_FIELDS)
            out["ip"] = self._delta(a["snmp"], b["snmp"], "Ip", IP_FIELDS)
        if a["soft"] is None or b["soft"] is None:
            out["softirq"] = common.unavailable(a["soft_why"] or b["soft_why"])
        else:
            d = {k: sum((y - x) % SOFTIRQ_WRAP for x, y in zip(a["soft"].get(k, []), v)) for k, v in b["soft"].items()}
            total = sum(d.values())
            sec = common.ok(net_rx=d.get("NET_RX", 0), net_tx=d.get("NET_TX", 0), total=total)
            if total > 0:
                sec["net_rx_share"] = d.get("NET_RX", 0) / total
                sec["net_tx_share"] = d.get("NET_TX", 0) / total
            else:
                sec["net_rx_share"] = common.unavailable("no softirq ran in the window")
            out["softirq"] = sec
        return out

    @staticmethod
    def _delta(a, b, proto, names):
        if proto not in a or proto not in b:
            return common.unavailable("no %s line in snmp" % proto)
        sec = common.ok()
        for n in names:
            if n in a[proto] and n in b[proto]:
                sec[NAMES[n]] = b[proto][n] - a[proto][n]
            else:
                sec[NAMES[n]] = common.unavailable("this kernel has no %s%s counter" % (proto, n))
        return sec
