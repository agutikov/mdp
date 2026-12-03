#!/usr/bin/env python3
"""Kernel counters: a socket-buffer overrun moves the drop counters; parsers; missing tools are unavailable.

The overrun test sends datagrams to a loopback UDP socket with a tiny receive buffer that nobody reads. Loopback delivers
synchronously, so the books balance exactly: sent = queued + dropped, and the drops show in the socket's own column of
/proc/net/udp, in `ss -uamn`, and in the host's UdpRcvbufErrors / UdpInErrors (which other traffic of the host can only
add to). Skipped, loudly, when the counters cannot be read.
"""
import os
import socket
import subprocess
import tempfile
import unittest

import helpers
import common
import kernelnet
import perfstat

SENT = 400
SIZE = 900


def readable():
    snmp, why = kernelnet.snmp()
    if snmp is None or "Udp" not in snmp or "RcvbufErrors" not in snmp["Udp"]:
        return why or "no Udp RcvbufErrors in /proc/net/snmp"
    socks, why = kernelnet.udp_sockets(os.getpid())
    if socks is None:
        return why
    return None


class Overrun(unittest.TestCase):
    def test_drop_counters_move(self):
        why = readable()
        if why:
            helpers.skip("the kernel counters are not readable here (%s)" % why)
        rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.addCleanup(rx.close)
        rx.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)  # the kernel raises it to its minimum
        rx.bind(("127.0.0.1", 0))
        port = rx.getsockname()[1]
        tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.addCleanup(tx.close)
        window = kernelnet.HostWindow()
        window.start()
        before = [s for s in kernelnet.udp_sockets(os.getpid())[0] if s["local_port"] == port][0]
        for i in range(SENT):
            tx.sendto(bytes(SIZE), ("127.0.0.1", port))
        host = window.stop()
        after = [s for s in kernelnet.udp_sockets(os.getpid())[0] if s["local_port"] == port][0]
        rx.setblocking(False)
        queued = 0
        while True:
            try:
                rx.recv(65536)
                queued += 1
            except BlockingIOError:
                break
        print("sent %d, queued %d, socket drops %d -> %d, rx queue %d bytes; host: %s" % (
            SENT, queued, before["drops"], after["drops"], after["rx_queue"],
            {k: v for k, v in host["udp"].items() if k in ("rcvbuf_errors", "in_errors", "in_datagrams", "out_datagrams")}))
        self.assertEqual(before["drops"], 0)
        self.assertGreater(after["drops"], 0, "the socket dropped nothing")
        self.assertGreater(after["rx_queue"], 0)
        self.assertEqual(queued + after["drops"], SENT, "every datagram is queued or dropped")
        # the host's counters moved by at least what this socket dropped (other traffic can only add)
        self.assertTrue(host["udp"]["available"])
        self.assertGreaterEqual(host["udp"]["rcvbuf_errors"], after["drops"])
        self.assertGreaterEqual(host["udp"]["in_errors"], after["drops"])
        self.assertGreaterEqual(host["udp"]["out_datagrams"], SENT)
        # (UdpInDatagrams counts when the application reads, after the window: not compared)
        # ss shows the same drops, when it can
        if common.which("ss"):
            r = subprocess.run(["ss", "-uamnpH"], capture_output=True, text=True)
            mine = [e for e in kernelnet.parse_ss(r.stdout, os.getpid()) if e["local"].endswith(":%d" % port)]
            if mine and "drops" in mine[0]:
                self.assertEqual(mine[0]["drops"], after["drops"])


class Parsers(unittest.TestCase):
    def test_snmp(self):
        snmp = kernelnet.parse_snmp("Ip: Forwarding FragOKs\nIp: 1 7\nUdp: InDatagrams RcvbufErrors\nUdp: 10 3\n")
        self.assertEqual(snmp["Udp"], {"InDatagrams": 10, "RcvbufErrors": 3})
        self.assertEqual(snmp["Ip"]["FragOKs"], 7)

    def test_proc_udp(self):
        text = ("  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode ref pointer drops\n"
                "  420: 0100007F:8A5C 00000000:0000 07 00000000:0000E100 00:00000000 00000000  1000        0 99999 2 0000000000000000 77\n")
        s = kernelnet.parse_proc_udp(text)
        self.assertEqual(s, [{"local_port": 0x8A5C, "tx_queue": 0, "rx_queue": 0xE100, "inode": 99999, "drops": 77}])

    def test_ss(self):
        text = ('UNCONN 57600 0 127.0.0.1:35101 0.0.0.0:* users:(("mdp_peer",pid=42,fd=3))\n'
                "\t skmem:(r57600,rb212992,t0,tb212992,f0,w0,o0,bl0,d5)\n"
                'UNCONN 0 0 0.0.0.0:60747 0.0.0.0:* users:(("other",pid=43,fd=21))\n'
                "\t skmem:(r0,rb212992,t0,tb212992,f0,w0,o48,bl0,d0)\n")
        got = kernelnet.parse_ss(text, 42)
        self.assertEqual(got, [{"recv_q": 57600, "send_q": 0, "local": "127.0.0.1:35101", "receive_buffer_bytes": 212992,
                                "send_buffer_bytes": 212992, "drops": 5}])

    def test_perf_csv_adds_core_types(self):
        text = ("508800,,cpu_atom/cycles/u,1627487,100,00,,\n<not counted>,,cpu_core/cycles/u,0,0,00,,\n"
                "314041,,cpu_atom/instructions/u,1627487,100,00,,\n<not counted>,,cpu_core/instructions/u,0,0,00,,\n"
                "<not supported>,,cpu_atom/cache-misses/u,0,100.00,,\n<not supported>,,cpu_core/cache-misses/u,0,100.00,,\n"
                "100,,cycles:u,1000,100.00,,\n50,,cycles:u,1000,60.00,,\n")
        got = perfstat.parse_csv(text)
        self.assertEqual(got["cycles"]["value"], 508800 + 100 + 50)
        self.assertEqual(got["cycles"]["running_percent"], 60.0)
        self.assertEqual(got["instructions"]["value"], 314041)
        self.assertIsNone(got["cache-misses"]["value"])
        self.assertEqual(got["cache-misses"]["why"], "not supported")


class SoftirqWindow(unittest.TestCase):
    """The softirq count of a window is the sum of the per-CPU differences modulo 2^32: a wrapped CPU does not make it negative."""

    def window(self, before, after):
        texts = iter([before, after])
        orig = common.read_text
        common.read_text = lambda p: (next(texts), None) if p == "/proc/softirqs" else orig(p)
        try:
            w = kernelnet.HostWindow()
            w.start()
            return w.stop()["softirq"]
        finally:
            common.read_text = orig

    def test_a_counter_that_wraps_inside_the_window(self):
        head = "          CPU0       CPU1\n"
        out = self.window(head + "    NET_RX:  4294967290        100\n    NET_TX:          0          0\n",
                          head + "    NET_RX:         10        150\n    NET_TX:          0          0\n")
        self.assertEqual(out["net_rx"], 16 + 50)
        self.assertEqual(out["net_tx"], 0)
        self.assertEqual(out["total"], 66)
        self.assertEqual(out["net_rx_share"], 1.0)

    def test_no_wrap(self):
        head = "          CPU0       CPU1\n"
        out = self.window(head + "    NET_RX:        100        200\n    TIMER:          5          5\n",
                          head + "    NET_RX:        130        200\n    TIMER:         15         25\n")
        self.assertEqual((out["net_rx"], out["total"]), (30, 60))


class MissingSources(unittest.TestCase):
    def setUp(self):
        self.empty = tempfile.mkdtemp(prefix="no_tools_")
        self.path = os.environ["PATH"]
        os.environ["PATH"] = self.empty  # no ss, no perf, no tc, no ethtool, no git

    def tearDown(self):
        os.environ["PATH"] = self.path

    def test_ss_missing(self):
        r = kernelnet.ss_queues(os.getpid())
        self.assertFalse(r["available"])
        self.assertIn("ss not found", r["reason"])
        self.assertNotIn("recv_q_peak", r)

    def test_perf_missing(self):
        p = perfstat.PerfStat(os.getpid())
        r = p.finish()
        self.assertFalse(r["available"])
        self.assertIn("perf not found", r["reason"])
        self.assertNotIn("cycles", r)

    def test_unreadable_sources(self):
        # a pid without /proc entries: every figure is unavailable with a reason
        old = common.proc_root
        common.proc_root = lambda pid: "/proc/no-such-process"
        try:
            w = kernelnet.HostWindow(1)
            w.start()
            out = w.stop()
        finally:
            common.proc_root = old
        self.assertFalse(out["udp"]["available"])
        self.assertFalse(out["ip"]["available"])
        self.assertIn("reason", out["udp"])
        self.assertTrue(out["softirq"]["available"] or "reason" in out["softirq"])


class PerfNotPermitted(unittest.TestCase):
    def test_paranoid_3_gives_the_owner_the_command(self):
        with tempfile.NamedTemporaryFile("w", delete=False) as f:
            f.write("3\n")
        old = perfstat.PARANOID
        perfstat.PARANOID = f.name
        try:
            r = perfstat.PerfStat(os.getpid()).finish()
        finally:
            perfstat.PARANOID = old
            os.unlink(f.name)
        self.assertFalse(r["available"])
        self.assertIn("perf_event_paranoid is 3", r["reason"])
        self.assertIn("sysctl -w kernel.perf_event_paranoid=2", r["owner_command"])
        self.assertIn("not run by the collectors", r["owner_command"])
        self.assertEqual(r["perf_event_paranoid"], 3)


if __name__ == "__main__":
    unittest.main()
