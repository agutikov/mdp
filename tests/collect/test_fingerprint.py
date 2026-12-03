#!/usr/bin/env python3
"""The fingerprint: complete, read-only, anonymous; the committed example has the live layout.

Reads the governor and the platform profile and never writes them (every open() of the run is recorded and none is
for writing); the output holds neither the host name, the home directory, the repository path nor the git identity.
"""
import builtins
import glob
import json
import os
import socket
import subprocess
import unittest

import helpers
import common
import fingerprint

EXAMPLE = os.path.join(helpers.COLLECT, "example", "run.json")  # its `fingerprint`


def governors():
    out = {}
    for p in glob.glob("/sys/devices/system/cpu/cpu[0-9]*/cpufreq/scaling_governor"):
        out[p] = open(p).read()
    return out


def shape(x):
    """The layout of a document: keys, with the values of lists and scalars reduced to their types; unavailable
    figures (which depend on the host) are reduced to one marker."""
    if isinstance(x, dict):
        if x.get("available") is False:
            return "unavailable-or-value"
        return {k: shape(v) for k, v in x.items() if k not in ("reason",)}
    return "unavailable-or-value"


class Fingerprint(unittest.TestCase):
    def test_read_only_and_anonymous(self):
        before = governors()
        opened = []
        real = builtins.open

        def recording(file, mode="r", *a, **k):
            opened.append((str(file), mode))
            return real(file, mode, *a, **k)

        builtins.open = recording
        try:
            fp = fingerprint.fingerprint(build_dir=os.path.join(helpers.ROOT, "build"))
        finally:
            builtins.open = real
        self.assertTrue(opened)
        writes = [o for o in opened if any(c in o[1] for c in "wax+")]
        self.assertEqual(writes, [], "the fingerprint opened files for writing")
        self.assertEqual(governors(), before, "the governor changed")
        text = json.dumps(fp)
        identifying = [socket.gethostname(), os.path.expanduser("~"), helpers.ROOT]
        for key in ("user.name", "user.email"):
            r = subprocess.run(["git", "config", key], capture_output=True, text=True, cwd=helpers.ROOT)
            if r.stdout.strip():
                identifying.append(r.stdout.strip())
        for ident in identifying:
            if ident:
                self.assertNotIn(ident, text, "the fingerprint holds %r" % ident)
        for k in ("kernel", "cpu", "power", "sysctl", "interfaces", "build", "git", "label"):
            self.assertIn(k, fp)
        self.assertIn("lo", fp["interfaces"])
        self.assertIn("qdisc", fp["interfaces"]["lo"])
        self.assertTrue(fp["label"].startswith(("orientation only", "measurement host")))

    def test_missing_tools_are_unavailable(self):
        old = os.environ["PATH"]
        os.environ["PATH"] = os.path.dirname(os.path.abspath(__file__))  # no tc, ethtool, git here
        try:
            fp = fingerprint.fingerprint()
        finally:
            os.environ["PATH"] = old
        lo = fp["interfaces"]["lo"]
        self.assertFalse(lo["qdisc"]["available"])
        self.assertIn("tc not found", lo["qdisc"]["reason"])
        self.assertFalse(lo["offloads"]["available"])
        self.assertFalse(fp["git"]["available"])
        self.assertFalse(fp["build"]["available"])

    def test_tools_are_recorded_only_when_given(self):
        self.assertNotIn("tools", fingerprint.fingerprint())
        fp = fingerprint.fingerprint(tools={"iperf": "iperf version 2.2.1 (4 Nov 2024) pthreads"})
        self.assertEqual(fp["tools"], {"iperf": "iperf version 2.2.1 (4 Nov 2024) pthreads"})

    def test_scrub(self):
        out = fingerprint.scrub({"a": ["/home/someone/x", "host1"]}, [("/home/someone", "~"), ("host1", "<host>")])
        self.assertEqual(out, {"a": ["~/x", "<host>"]})

    def test_label_names_the_profile(self):
        fp = {"power": {"ac_online": True, "platform_profile": "performance"}, "cpu": {"governor": {"performance": 4}}}
        self.assertTrue(fingerprint.label(fp).startswith("measurement host"))
        fp["power"]["platform_profile"] = "balanced"
        self.assertEqual(fingerprint.label(fp), "orientation only: profile=balanced, ac=True, governor=performance")
        fp["power"]["ac_online"] = False
        self.assertIn("ac=False", fingerprint.label(fp))

    def test_example_is_current_and_scrubbed(self):
        with open(EXAMPLE) as f:
            ex = json.load(f)["fingerprint"]
        live = fingerprint.fingerprint(build_dir=os.path.join(helpers.ROOT, "build"))
        # a key of the live fingerprint that the example lacks means the example is out of date
        self.assertEqual(set(ex), set(live))
        for k in ex:
            if isinstance(ex[k], dict) and isinstance(live[k], dict) and ex[k].get("available") is not False and live[k].get("available") is not False:
                self.assertEqual(set(ex[k]), set(live[k]), "section %s of the example differs from the live layout" % k)
        # the whole record: the summaries and the collectors carry no identity either
        text = open(EXAMPLE).read()
        for ident in (socket.gethostname(), os.path.expanduser("~"), helpers.ROOT):
            self.assertNotIn(ident, text)
        self.assertNotIn("@", json.dumps(ex))
        self.assertTrue(ex["label"].startswith(("orientation only", "measurement host")))


if __name__ == "__main__":
    unittest.main()
