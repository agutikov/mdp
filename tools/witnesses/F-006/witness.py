#!/usr/bin/env python3
"""F-006: process-global state; load generator inside the library.

(a) the original's shared library exports its state as global data symbols;
(b) a program that starts two receivers through the public header fails at the
    second (one socket object, one io_context, one receiver state per process);
(c) the only way to give the sender a destination also switches the built-in
    load generator on (no call sends an application message).
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    original_peer()
    od = original_dir()
    lib = os.path.join(od, "build", "src", "mdp", "libmdp.so")
    syms = subprocess.run(["nm", "-C", "-D", "--defined-only", lib], capture_output=True, text=True).stdout
    want = ["sock", "io_context", "rstate", "sstate", "peer_by_addr", "last_peer_id", "number_of_load_messages",
            "receiver_thread", "sender_thread"]
    have = {m.group(2): m.group(1) for m in re.finditer(r"^\S+ ([BbDdGg]) (\w+)$", syms, re.M)}
    say("exported global data symbols present: %s" % ", ".join(w for w in want if w in have))
    say("exported global data symbols missing: %s" % (", ".join(w for w in want if w not in have) or "none"))
    exe = os.path.join(os.environ.get("TMPDIR", "/tmp"), "witness-F006-two-instances")
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "two_instances.cc")
    subprocess.run(["g++", "-std=c++20", "-I" + os.path.join(od, "include"), src, "-o", exe,
                    "-L" + os.path.dirname(lib), "-lmdp", "-Wl,-rpath," + os.path.dirname(lib), "-pthread"],
                   check=True)
    out = subprocess.run([exe, str(free_port()), str(free_port())], capture_output=True, text=True, timeout=10).stdout
    os.unlink(exe)
    for line in out.splitlines():
        say(line)
    gen = source_lines(r"gen_load = true")
    say("source: the call that sets the destination also enables the generator: %s"
        % "; ".join("%d: %s" % (n, l.strip()) for n, l in gen))
    hdr = open(os.path.join(od, "include/mdp.h")).read()
    say("public header declares a send-message function: %s" % ("yes" if re.search(r"mdp_send", hdr) else "no"))


run_witness(main)
