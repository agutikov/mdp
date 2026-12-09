#!/usr/bin/env python3
"""mutation_copies.py TEST_COPIES: the test of the library's copies catches a library that copies more.

TEST_COPIES is test_copies of a build made with -Dmutations=true. With no mutation selected it passes (the control); with
copy_on_commit (commit_message() copies the blocks of a message once more, counted as a copy in) it must fail.
"""
import os
import subprocess
import sys

exe = sys.argv[1]


def run(mutation):
    env = dict(os.environ)
    env.pop("MDP_MUTATION", None)
    if mutation:
        env["MDP_MUTATION"] = mutation
    return subprocess.run([exe], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=600)


control = run(None)
if control.returncode != 0:
    print("control: the copy test fails without a mutation:\n" + control.stderr[-2000:])
    sys.exit(1)
failed = False
for mutation in ("copy_on_commit",):
    r = run(mutation)
    if r.returncode == 0:
        print("%s: the copy test passes with the mutation on" % mutation)
        failed = True
    else:
        print("%s: caught (%d lines)" % (mutation, len(r.stderr.splitlines())))
sys.exit(1 if failed else 0)
