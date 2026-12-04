#!/usr/bin/env python3
"""selftest_plan_checks.py: the three small checks of the process files, each against a tree built here.

  * tools/check_links.py: a link to a missing file is found, one to a file that exists is not; links in code blocks and inline
    code, URLs and bare fragments are not links; a fragment after a path is cut off; a directory is a target
  * tools/check_findings.py: an unresolved finding needs a witness directory; a status saying `open` is unresolved even if it
    says `not fixed`; a report's limitation table needs a finding id in every row, ids that are in the register, and every
    unresolved finding of the register
  * tools/baseline_builds.py: a repository of three commits (the library unchanged across two, changed in the third) and a runs
    table: the page is written, `--check` finds it current, finds it stale when the table changes, and fails when the library trees
    differ between the commits of the runs; a row with no commit is not a build; an unknown commit is an unreadable input

Counts and files only: nothing reads a clock.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
TOOLS = HERE
failures = []


def check(cond, what):
    if not cond:
        failures.append(what)
        print("FAIL: " + what)


def run(script, *args, cwd=None):
    p = subprocess.run([sys.executable, os.path.join(TOOLS, script)] + list(args), capture_output=True, text=True, cwd=cwd)
    return p.returncode, p.stdout + p.stderr


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf8") as fh:
        fh.write(text)


def test_links(tmp):
    d = os.path.join(tmp, "links")
    write(os.path.join(d, "a.md"), "# A\n[ok](b.md) [dir](sub) [frag](b.md#section) [url](https://example.org/x) [self](#top)\n")
    write(os.path.join(d, "b.md"), "# B\n")
    os.makedirs(os.path.join(d, "sub"))
    rc, out = run("check_links.py", d)
    check(rc == 0, "links that resolve pass: " + out)
    write(os.path.join(d, "c.md"), "[gone](missing.md)\n[gone too](sub/none.md#x)\n")
    rc, out = run("check_links.py", d)
    check(rc == 1 and "c.md:1: missing.md" in out and "c.md:2: sub/none.md#x" in out, "missing targets named with file and line: " + out)
    write(os.path.join(d, "c.md"), "`[x](nope.md)` and\n```\n[y](nope2.md)\n```\n[z](b.md)\n")
    rc, out = run("check_links.py", d)
    check(rc == 0, "code blocks and inline code are not links: " + out)


REGISTER = """# Findings

| Id | Topic | Kind | Status |
| --- | --- | --- | --- |
| [F-001](F-001.md) | a bug | bug | fixed in P1, regression |
| [F-002](F-002.md) | a limit | limitation | confirmed (`tools/witnesses/F-002`), open: found by P4 |
| [F-003](F-003.md) | flaky | flaky test | confirmed (`tools/witnesses/F-003`), open: filed, not fixed |
| [F-004](F-004.md) | design | design limit | confirmed (`tools/witnesses/F-004`) |
| [F-005](F-005.md) | explained | performance | explained in P1a |
"""


def test_findings(tmp):
    d = os.path.join(tmp, "findings")
    for i in range(1, 6):
        write(os.path.join(d, "F-00%d.md" % i), "# F\n")
    write(os.path.join(d, "README.md"), REGISTER)
    w = os.path.join(tmp, "witnesses")
    for i in (2, 3, 4):
        write(os.path.join(w, "F-00%d" % i, "run.sh"), "#!/bin/sh\n")
    reg = ["--register", os.path.join(d, "README.md"), "--witnesses", w]
    rc, out = run("check_findings.py", *reg)
    check(rc == 0 and "5 findings, 3 unresolved" in out, "a consistent register passes (three unresolved: F-002, F-003 open, F-004 confirmed only): " + out)
    os.remove(os.path.join(w, "F-003", "run.sh"))
    rc, out = run("check_findings.py", *reg)
    check(rc == 1 and "F-003 is unresolved" in out, "an open finding with an empty witness directory fails: " + out)
    write(os.path.join(w, "F-003", "run.sh"), "x\n")
    rep = os.path.join(tmp, "report.md")
    table = "## 5. Limitations and defects\n\n| Id | What |\n| --- | --- |\n| F-002 | a |\n| F-003 | b |\n| F-004 | c |\n\n## 6. Next\n\n| not | a finding |\n"
    write(rep, table)
    rc, out = run("check_findings.py", *reg, "--report", rep)
    check(rc == 0, "a report that lists every unresolved finding passes: " + out)
    write(rep, table.replace("| F-004 | c |\n", ""))
    rc, out = run("check_findings.py", *reg, "--report", rep)
    check(rc == 1 and "F-004 is unresolved" in out and "not in the limitation table" in out, "an unresolved finding missing from the report fails: " + out)
    write(rep, table.replace("| F-004 | c |\n", "| F-004 | c |\n| F-009 | d |\n| no id | e |\n"))
    rc, out = run("check_findings.py", *reg, "--report", rep)
    check(rc == 1 and "F-009 is in the limitation table but not in the register" in out and "without a finding id: | no id | e |" in out,
          "an id the register lacks and a row with no id both fail: " + out)
    write(rep, "# nothing\n")
    rc, out = run("check_findings.py", *reg, "--report", rep)
    check(rc == 1 and "has no limitation table" in out, "a report with no table fails: " + out)


def git(repo, *args):
    p = subprocess.run(["git", "-C", repo, "-c", "user.name=t", "-c", "user.email=t@example.org"] + list(args), capture_output=True, text=True)
    if p.returncode != 0:
        raise RuntimeError(p.stderr)
    return p.stdout.strip()


def commit(repo, files, msg):
    for p, t in files.items():
        write(os.path.join(repo, p), t)
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", msg)
    return git(repo, "rev-parse", "HEAD")


def runs_table(path, commits):
    rows = ["sweep,run_id,variant,parameter,value,repeat,state,kind,orientation_only,commit"]
    for i, c in enumerate(commits):
        rows.append("s1,r%d,unoptimized,size,64,%d,complete,used,yes,%s" % (i, i + 1, c))
    write(path, "\n".join(rows) + "\n")


def test_builds(tmp):
    repo = os.path.join(tmp, "repo")
    os.makedirs(repo)
    git(repo, "init", "-q")
    base = {"src/a.cc": "int a;\n", "include/h.h": "int h;\n", "tools/bench/tcp_framed.cc": "int t;\n", "README.md": "x\n"}
    c1 = commit(repo, base, "one")
    c2 = commit(repo, {"README.md": "y\n", "tools/bench/tcp_framed.cc": "int t2;\n"}, "two: docs and a baseline fix, library untouched")
    results = os.path.join(repo, "results")
    runs_table(os.path.join(results, "s1.runs.csv"), [c1[:12], c2[:12], ""])
    args = ["--repo", repo]
    rc, out = run("baseline_builds.py", *args)
    page = os.path.join(results, "baseline-builds.md")
    text = open(page, encoding="utf8").read() if os.path.exists(page) else ""
    check(rc == 0 and "**identical**" in text, "the page is written when the library trees agree: " + out)
    check(c1 in text and c2 in text and "Reference for P5**: commit `%s`" % c2 in text, "both commits in full and the newer one as the reference")
    lines = [l for l in text.splitlines() if l.startswith("| `")]
    check(len(lines) == 2 and lines[0].split("|")[3].strip() != lines[1].split("|")[3].strip(),
          "two builds listed (the empty commit is none), and the baselines' sources differ between them")
    rc, out = run("baseline_builds.py", *args, "--check")
    check(rc == 0, "--check finds the page current: " + out)
    write(page, text + "edited by hand\n")
    rc, out = run("baseline_builds.py", *args, "--check")
    check(rc == 1 and "stale" in out, "--check finds an edited page stale: " + out)
    rc, out = run("baseline_builds.py", *args)
    c3 = commit(repo, {"src/a.cc": "int a2;\n"}, "three: the library changes")
    runs_table(os.path.join(results, "s1.runs.csv"), [c1[:12], c3[:12]])
    rc, out = run("baseline_builds.py", *args)
    text = open(page, encoding="utf8").read()
    check(rc == 1 and "DIFFERENT" in text and "differ between the commits" in out, "differing library trees fail and say so: " + out)
    rc, out = run("baseline_builds.py", *args, "--check")
    check(rc == 1, "--check fails while the trees differ even if the page is current")
    runs_table(os.path.join(results, "s1.runs.csv"), ["0123456789ab"])
    rc, out = run("baseline_builds.py", *args)
    check(rc == 2, "a commit the history lacks is an unreadable input (status 2): %d %s" % (rc, out))


def main():
    with tempfile.TemporaryDirectory() as tmp:
        test_links(tmp)
        test_findings(tmp)
        test_builds(tmp)
    if failures:
        print("%d check(s) failed" % len(failures))
        return 1
    print("selftest_plan_checks: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
