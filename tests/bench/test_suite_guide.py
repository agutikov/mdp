#!/usr/bin/env python3
"""test_suite_guide.py: the suite section of tools/bench/README.md is true because its commands are run here, with nothing measured and no clock read.

The guide marks its fenced blocks:

  ```sh guide-test    run here, on the fixtures of tests/bench/test_suite.py (stand-in peer, fake environment scripts, a scratch repository): `plan`, `preflight` and
                      the smoke profile. In a block `DATA` is the directory the last `run` or `all` made and `FIRST` the first one of the block; every command must
                      exit 0. The stand-in peer writes no run record, so the tables of a directory made here cannot be derived again: `report DATA --check` is
                      therefore run on the made-up directory of tests/bench/make_suite_fixture.py, whose report `report DATA` has just written (the smoke profile
                      on a real build is the proof of the same line: the suite's proof page).
  ```sh guide-owner   not run (the full profile, a root step, the owner's files): each `./run_benchmarks.sh` line is parsed by the suite's own argument parser, so a
                      subcommand or option that does not exist fails here.
  ```sh guide-root    the commands the owner may run as root or to change the profile: they must be the `[[root_step]]` commands of the manifest, no more, no fewer.

The block that shows `--scale quick` runs `run` with the stand-in runner (the real runner at its quick override takes seconds a point). The block that shows `--jobs` needs two lanes of
five cores and the core of CPU 0 (12 CPUs): on a smaller host only its `plan` line is run.

Also held: every fenced block of the guide that has a `./run_benchmarks.sh` line is marked (none is left untested by accident), a `guide-test` line is a
`./run_benchmarks.sh` command, every subcommand of the suite is exercised by a `guide-test` block, and the guide shows the one-line wrapper's name only.

Counts, names and exit statuses only.
"""
import os
import re
import shlex
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, HERE)
import make_suite_fixture as msf  # noqa: E402
import suite  # noqa: E402
import test_suite as ts  # noqa: E402
from lib import suite_manifest as sm  # noqa: E402

GUIDE = os.path.join(ROOT, "tools", "bench", "README.md")
WRAPPER = "./run_benchmarks.sh"
KINDS = ("guide-test", "guide-owner", "guide-root")
failures = ts.failures
check = ts.check


def blocks(path=GUIDE):
    """[(kind or None, [lines])] of every fenced block of the guide; kind from the info string (`sh guide-test`)."""
    out, cur, kind = [], None, None
    with open(path, encoding="utf-8") as f:
        for line in f.read().splitlines():
            m = re.match(r"^```(.*)$", line)
            if m and cur is None:
                info = m.group(1).split()
                kind = next((k for k in info if k in KINDS), None)
                cur = []
            elif m and cur is not None:
                out.append((kind, cur))
                cur = None
            elif cur is not None:
                cur.append(line)
    return out


def commands(lines):
    """The commands of a block: comments (` # ...`) and the redirect to a log (`2>&1 | tee ...`) dropped; blank lines skipped."""
    out = []
    for line in lines:
        line = re.sub(r"\s+#.*$", "", line).strip()
        line = re.sub(r"\s*2>&1\s*\|\s*tee\s+\S+$", "", line)
        if line:
            out.append(line)
    return out


def wrapper_args(cmd):
    toks = shlex.split(cmd)
    return toks[1:] if toks and toks[0] == WRAPPER else None


def run_block(tmp, n, cmds):
    """Run the commands of one `guide-test` block on a fresh fixture; DATA and FIRST are substituted; returns the subcommands run."""
    fx = ts.Fix(tmp, "guide%d" % n)
    made = []
    subs = []
    quick_block = any(c.split().count("--scale") and "quick" in c.split() for c in cmds)
    if any("--jobs" in c.split() for c in cmds) and len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the guide's parallel block, but its plan): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        cmds = [c for c in cmds if (wrapper_args(c) or [""])[0] == "plan"]
    os.makedirs(fx.out, exist_ok=True)

    def listing():
        return set(d for d in os.listdir(fx.out) if d.startswith("suite-"))

    for cmd in cmds:
        argv = wrapper_args(cmd)
        if argv is None:
            check(False, "a guide-test line is a `%s` command: %s" % (WRAPPER, cmd))
            continue
        sub = argv[0]
        subs.append(sub)
        subst = {"DATA": os.path.join(fx.out, made[-1]) if made else "DATA", "FIRST": os.path.join(fx.out, made[0]) if made else "FIRST"}
        argv = [subst.get(a, a) for a in argv]
        if sub == "report" and "--check" in argv:
            fake = os.path.join(tmp, "made_up%d" % n)
            msf.build(fake)
            check(suite.main(["report", fake]) == 0, "report of the made-up directory, the one `%s` is run on" % cmd)
            argv = [fake if a == subst["DATA"] else a for a in argv]
        before = listing()
        if sub in ("run", "all") and quick_block:
            # the quick override is seconds a run: the stand-in runner plans as the runner does and takes no time (the real runner's --quick is held by tests/bench/test_runner.py)
            rc, out, err = fx.go(*argv)
        elif sub in ("run", "all"):
            extra = ["--runner-arg=--no-record", "--runner-arg=--noise-seconds", "--runner-arg=0.05", "--runner-arg=--noise-limit=1.0"]   # the host's own load is not what the guide test asserts
            rc, out, err = fx.go(*(argv + extra), fake_runner=False, env=fx.env(fake_proc=False))
        elif sub in ("plan", "preflight"):
            rc, out, err = fx.go(*argv)
        else:  # check, report, compare: they read a directory and take no host options
            import contextlib
            import io
            o, e = io.StringIO(), io.StringIO()
            old_cwd = os.getcwd()
            try:
                with contextlib.redirect_stdout(o), contextlib.redirect_stderr(e):
                    try:
                        rc = suite.main(argv)
                    except SystemExit as ex:
                        rc = ex.code if isinstance(ex.code, int) else 2
            finally:
                os.chdir(old_cwd)
            out, err = o.getvalue(), e.getvalue()
        check(rc == 0, "`%s` exits 0 on the fixtures (exit %s): %s" % (cmd, rc, (out + err)[-500:]))
        for d in sorted(listing() - before):
            made.append(d)
        if sub in ("plan", "preflight"):
            check(len(out) > 0, "`%s` prints something" % cmd)
        if sub == "check":
            check(out.rstrip().endswith("check: ok, exit 0"), "`%s` ends with `check: ok, exit 0`: %s" % (cmd, out[-200:]))
        if sub == "run" and "--resume" in argv:
            check(out.count(" ran before") >= 1 and " start (" not in out, "`%s` starts no item" % cmd)
    return subs, made


def main():
    if not shutil.which("setpriv"):
        print("SKIPPED: setpriv (util-linux) is not installed")
        return 0
    if len(os.sched_getaffinity(0)) < 5:
        print("SKIPPED: the smoke profile's runs are pinned to 4 CPUs and the runner needs one more, this host has %d" % len(os.sched_getaffinity(0)))
        return 0
    os.chdir(ROOT)
    bl = blocks()
    marked = [(k, b) for k, b in bl if k]
    check(len(marked) >= 6, "the guide has marked blocks: %d" % len(marked))
    # every block with a wrapper line is marked
    for k, b in bl:
        if k is None and any(WRAPPER in l for l in b):
            check(False, "a block of the guide with a `%s` line is not marked guide-test or guide-owner: %s" % (WRAPPER, b[0]))
    # guide-owner: parse every wrapper line with the suite's own parser
    ap = suite.parser()
    n_owner = 0
    for k, b in bl:
        if k != "guide-owner":
            continue
        for cmd in commands(b):
            argv = wrapper_args(cmd)
            if argv is None:
                continue
            n_owner += 1
            try:
                import contextlib
                import io
                with contextlib.redirect_stderr(io.StringIO()) as e:
                    ns = ap.parse_args(argv)
                check(ns.cmd is not None, "guide-owner command names a subcommand: %s" % cmd)
            except SystemExit:
                check(False, "guide-owner command is not accepted by the suite's parser: %s" % cmd)
    check(n_owner >= 5, "the owner's blocks have commands: %d" % n_owner)
    # guide-root: the manifest's root commands, verbatim
    m = sm.load()
    want = sorted(c for r in m.root_steps for c in r["commands"] if c.startswith(("sudo ", "powerprofilesctl")))
    have = sorted(c for k, b in bl if k == "guide-root" for c in commands(b))
    check(have == want, "the guide's root commands are the manifest's:\n  guide only: %s\n  manifest only: %s" % (sorted(set(have) - set(want)), sorted(set(want) - set(have))))
    # guide-test: run
    seen = set()
    with tempfile.TemporaryDirectory(prefix="bench_guide_test_", dir=os.environ.get("TMPDIR")) as tmp:
        n = 0
        for k, b in bl:
            if k != "guide-test":
                continue
            n += 1
            subs, made = run_block(tmp, n, commands(b))
            seen.update(subs)
    every = {"preflight", "plan", "run", "report", "check", "compare", "all"}
    check(seen == every, "every subcommand is shown in a guide-test block and run: missing %s" % sorted(every - seen))
    if failures:
        print("%d of %d checks failed" % (len(failures), ts.checks[0]))
        return 1
    print("test_suite_guide: %d checks passed (%d guide-test blocks run, %d owner commands parsed)" % (ts.checks[0], n, n_owner))
    return 0


if __name__ == "__main__":
    sys.exit(main())
