#!/usr/bin/env python3
"""The review checks of src/ and include/, one command each.

  tools/review.py warnings      the whole warning set (meson option src_warnings=review) with g++ and clang++,
                                each as built and with the trace and mutation code compiled in
  tools/review.py tidy          clang-tidy with .clang-tidy over the units of build/compile_commands.json under src/
                                (--checks LIST: another selection, for example checks .clang-tidy turns off)
  tools/review.py cppcheck      cppcheck (warning, style, performance, portability) over src/ include/
  tools/review.py unused        tools/check_unused_symbols.py
  tools/review.py all           the four

Without --gate: prints the findings per check, writes every finding (once per place and message, however many units
see it) to build/review/<tool>.txt, or
to DIR/<tool>.txt with --save DIR. Exit 0: no finding; 1: findings; 2: a tool could not make the check. A tool that
is not installed says "SKIPPED: ... NOT run" and counts as no finding.

With --gate (what run_tests.sh runs):
  warnings  builds src/ with clang++ and -Dsrc_warnings=gate, in build/clang (the other builds of the gate are g++)
  tidy      fails on a finding of a check that tools/review.toml does not list as open, and on a listed check that
            has no finding any more (take it off the list: from then on it is held)
  cppcheck  the same with cppcheck's ids
  unused    fails on any unused symbol (there is no list: what stays is marked where it is defined)
A tool that is not installed, or is another version than tools/review.toml names (its findings differ), is skipped
by name.
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tomllib

ROOT = os.path.realpath(os.path.join(os.path.dirname(__file__), ".."))
OUT = os.path.join(ROOT, "build", "review")
LISTS = os.path.join(ROOT, "tools", "review.toml")
SRC_TARGETS = ["src/mdp/libmdp.so", "src/peer/mdp_peer"]
ANSI = re.compile(r"\x1b\[[0-9;]*[mK]")
VARIANTS = {"as-built": [], "trace-mutations": ["-Dmdp_trace=true", "-Dmutations=true"]}


class Cannot(Exception):
    """The check could not be made."""


class Skipped(Exception):
    pass


def run(cmd, **kw):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, **kw)


def need(tool):
    if not shutil.which(tool):
        raise Skipped("%s not installed" % tool)


def tree_path(path, base, build=None):
    """`path` as a path of the tree, or None; the staged copies of the public headers are the headers."""
    full = os.path.realpath(os.path.join(base, path))
    for b in [build, os.path.join(ROOT, "build")]:
        if b and full.startswith(os.path.join(os.path.realpath(b), "include") + os.sep):
            return os.path.join("include", os.path.relpath(full, os.path.join(os.path.realpath(b), "include")))
    if full.startswith((os.path.join(ROOT, "src") + os.sep, os.path.join(ROOT, "include") + os.sep)):
        return os.path.relpath(full, ROOT)
    return None


def configure(build, options, env=None):
    base = ["-Dwarning_level=3", "-Dcpp_std=c++23"] + options
    if os.path.exists(os.path.join(build, "build.ninja")):
        r = run(["meson", "configure", build] + base)
    else:
        r = run(["meson", "setup", build] + base, env=env)
    if r.returncode:
        raise Cannot("meson: %s%s" % (r.stdout, r.stderr))


# --- compiler warnings -------------------------------------------------------

WARNING = re.compile(r"^(.+?):(\d+):(\d+): warning: (.*) \[-W([^\]=]+)(?:=[^\]]*)?\]$")


def warnings_of(compiler):
    """(findings, findings outside the tree) of both variants of the review build."""
    need(compiler)
    found, outside = set(), set()
    for variant, options in VARIANTS.items():
        build = os.path.join(OUT, "warnings-%s-%s" % (compiler, variant))
        shutil.rmtree(build, ignore_errors=True)  # a warning shows only when the unit is compiled
        configure(build, ["-Dsrc_warnings=review", "-Db_colorout=never"] + options, dict(os.environ, CXX=compiler))
        r = run(["ninja", "-C", build] + SRC_TARGETS)
        if r.returncode:
            raise Cannot("%s, %s: the build failed:\n%s" % (compiler, variant, r.stdout[-4000:]))
        for line in ANSI.sub("", r.stdout + r.stderr).splitlines():
            m = WARNING.match(line)
            if not m:
                continue
            rel = tree_path(m[1], build, build)
            item = (rel or os.path.normpath(os.path.join(build, m[1])), int(m[2]), int(m[3]), "-W" + m[5], m[4])
            (found if rel else outside).add(item)
    return found, outside


def warnings_gate():
    need("clang++")
    build = os.path.join(ROOT, "build", "clang")
    configure(build, ["-Dsrc_warnings=gate"], dict(os.environ, CXX="clang++"))
    r = subprocess.run(["ninja", "-C", build] + SRC_TARGETS, cwd=ROOT)
    return r.returncode


# --- clang-tidy --------------------------------------------------------------

TIDY = re.compile(r"^(.+?):(\d+):(\d+): (?:warning|error): (.*) \[([^\]]+)\]$")


def tidy_version():
    need("clang-tidy")
    m = re.search(r"LLVM version (\d+)", run(["clang-tidy", "--version"]).stdout)
    return m[1] if m else "?"


def tidy(build, jobs, checks=None):
    need("clang-tidy")
    database = os.path.join(build, "compile_commands.json")
    if not os.path.exists(database):
        configure(build, [])
    units = []
    with open(database) as f:
        for e in json.load(f):
            rel = tree_path(e["file"], e["directory"], build)
            if not rel or not rel.startswith("src" + os.sep):
                continue
            t = shlex.split(e["command"])
            if os.path.basename(t[0]) in ("ccache", "sccache"):
                t = t[1:]
            units.append({"directory": e["directory"], "file": e["file"],
                          "arguments": [a for a in t if a != "-Werror"] + ["-Wno-unknown-warning-option"]})
    if not units:
        raise Cannot("no unit of src/ in %s" % database)
    where = os.path.join(OUT, "tidy-database")
    os.makedirs(where, exist_ok=True)
    with open(os.path.join(where, "compile_commands.json"), "w") as f:
        json.dump(units, f, indent=1)

    def one(unit):
        source = os.path.normpath(os.path.join(unit["directory"], unit["file"]))
        r = run(["clang-tidy", "-p", where, "--quiet", source] + (["--checks=" + checks] if checks else []))
        return source, unit["directory"], r

    found, errors = set(), []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for source, directory, r in pool.map(one, units):
            matched = 0
            for line in r.stdout.splitlines():
                m = TIDY.match(line)
                if not m:
                    continue
                matched += 1
                checks = [c for c in m[5].split(",") if not c.startswith("-")]
                if "clang-diagnostic-error" in checks:
                    errors.append(line)
                    continue
                rel = tree_path(m[1], directory, build)
                if rel:
                    for c in checks:
                        found.add((rel, int(m[2]), int(m[3]), c, m[4]))
            if r.returncode and not matched:
                errors.append("%s: clang-tidy exit %d: %s" % (source, r.returncode, r.stderr[-1000:]))
    if errors:
        raise Cannot("units clang-tidy does not parse:\n" + "\n".join(sorted(set(errors))[:20]))
    return found


# --- cppcheck ----------------------------------------------------------------

CPPCHECK = re.compile(r"^(.+?):(\d+):(\d+): \w+: (.*) \[(\w+)\]$")


def cppcheck_version():
    need("cppcheck")
    m = re.search(r"(\d+\.\d+)", run(["cppcheck", "--version"]).stdout)
    return m[1] if m else "?"


def cppcheck(jobs):
    need("cppcheck")
    cache = os.path.join(OUT, "cppcheck-cache")
    shutil.rmtree(cache, ignore_errors=True)
    os.makedirs(cache)
    # Not asked of cppcheck: unusedFunction (tools/check_unused_symbols.py answers it, tells overloads apart and sees
    # tests/ and tools/); shadowFunction (parameters and locals named peer or peers after the member function
    # context::peer are the domain's word; a variable that hides a variable is held by -Wshadow).
    r = run(["cppcheck", "--enable=warning,style,performance,portability", "--std=c++23", "--suppress=shadowFunction",
             "--language=c++", "--inline-suppr", "--suppress=missingIncludeSystem", "--quiet", "-j", str(jobs),
             "--cppcheck-build-dir=" + cache, "--template={file}:{line}:{column}: {severity}: {message} [{id}]",
             "--template-location=", "-I", "include", "-I", "src/mdp", "-I", "src/peer", "src", "include"])
    if r.returncode:
        raise Cannot("cppcheck exit %d: %s" % (r.returncode, r.stderr[-2000:]))
    found, other = set(), []
    for line in r.stderr.splitlines():
        m = CPPCHECK.match(line)
        if m:
            found.add((tree_path(m[1], ROOT) or m[1], int(m[2]), int(m[3]), m[5], m[4]))
        elif line.strip():
            other.append(line)
    if other:
        raise Cannot("cppcheck output that is no finding:\n" + "\n".join(other[:20]))
    return found


# --- report and gate ---------------------------------------------------------

def report(name, found, save):
    os.makedirs(save, exist_ok=True)
    path = os.path.join(save, name + ".txt")
    with open(path, "w") as f:
        for rel, line, col, check, message in sorted(found):
            f.write("%s:%d:%d: [%s] %s\n" % (rel, line, col, check, message))
    counts = collections.Counter(item[3] for item in found)
    print("%s: %d findings of %d checks in %d files (%s)"
          % (name, len(found), len(counts), len({item[0] for item in found}), os.path.relpath(path, ROOT)))
    for check, n in sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])):
        print("  %5d  %s" % (n, check))
    return 1 if found else 0


def report_warnings(save):
    status = 0
    for compiler in ("g++", "clang++"):
        try:
            found, outside = warnings_of(compiler)
        except Skipped as e:
            print("SKIPPED: %s; its warnings NOT run" % e, file=sys.stderr)
            continue
        status |= report("warnings-" + compiler, found, save)
        if outside:
            places = collections.Counter((i[3], i[0]) for i in outside)
            for (flag, path), n in sorted(places.items()):
                print("  outside the tree (third party, not counted): %d %s in %s" % (n, flag, path))
    return status


def report_unused(build, save):
    r = run([sys.executable, os.path.join("tools", "check_unused_symbols.py"), "--build", build, "--test-only"])
    sys.stderr.write(r.stderr)
    if r.returncode == 77:
        return 0
    if r.returncode > 1:
        raise Cannot("check_unused_symbols.py exit %d" % r.returncode)
    os.makedirs(save, exist_ok=True)
    path = os.path.join(save, "unused.txt")
    with open(path, "w") as f:
        f.write(r.stdout)
    kinds = collections.Counter(m[1] for m in re.finditer(r"^\S+: unused (\w+(?: field)?) ", r.stdout, re.M))
    tests = len(re.findall(r"^\S+: only tests use ", r.stdout, re.M))
    print("unused: %d unused symbols, %d that only tests/ uses (%s)"
          % (sum(kinds.values()), tests, os.path.relpath(path, ROOT)))
    for kind, n in sorted(kinds.items(), key=lambda kv: (-kv[1], kv[0])):
        print("  %5d  %s" % (n, kind))
    return r.returncode


def gate(name, version_of, take):
    with open(LISTS, "rb") as f:
        wanted = tomllib.load(f)[name]
    version = version_of()
    if version != wanted["version"]:
        raise Skipped("%s is version %s, tools/review.toml names %s" % (name, version, wanted["version"]))
    found = take()
    open_checks = set(wanted["open"])
    new = sorted(i for i in found if i[3] not in open_checks)
    stale = sorted(open_checks - {i[3] for i in found})
    for rel, line, col, check, message in new:
        print("%s:%d:%d: [%s] %s" % (rel, line, col, check, message))
    for check in stale:
        print("tools/review.toml: %s lists '%s' as open, and it has no finding: take it off the list" % (name, check))
    if new or stale:
        print("review %s --gate: FAIL: %d findings of held checks, %d stale entries" % (name, len(new), len(stale)))
        return 1
    print("review %s --gate: ok (%d findings, all of the %d open checks)" % (name, len(found), len(open_checks)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("tool", choices=("warnings", "tidy", "cppcheck", "unused", "all"))
    ap.add_argument("--gate", action="store_true")
    ap.add_argument("--checks", help="tidy: a --checks list for clang-tidy on top of .clang-tidy, for a report")
    ap.add_argument("--save", default=OUT, help="where the full findings go (default: build/review)")
    ap.add_argument("--build", default=os.path.join(ROOT, "build"), help="build directory with compile_commands.json")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    opts = ap.parse_args()
    if opts.checks and (opts.gate or opts.tool != "tidy"):
        ap.error("--checks is for the report of tidy")

    build, save = os.path.abspath(opts.build), os.path.abspath(opts.save)
    tools = ("warnings", "tidy", "cppcheck", "unused") if opts.tool == "all" else (opts.tool,)
    status = 0
    for tool in tools:
        try:
            if opts.gate:
                if tool == "warnings":
                    rc = warnings_gate()
                elif tool == "tidy":
                    rc = gate("tidy", tidy_version, lambda: tidy(build, opts.jobs))
                elif tool == "cppcheck":
                    rc = gate("cppcheck", cppcheck_version, lambda: cppcheck(opts.jobs))
                else:
                    rc = report_unused(build, save) # fails on any unused symbol: there is no list of open ones
            elif tool == "warnings":
                rc = report_warnings(save)
            elif tool == "tidy":
                rc = report("tidy", tidy(build, opts.jobs, opts.checks), save)
            elif tool == "cppcheck":
                rc = report("cppcheck", cppcheck(opts.jobs), save)
            else:
                rc = report_unused(build, save)
        except Skipped as e:
            print("SKIPPED: %s; %s NOT run" % (e, tool), file=sys.stderr)
            rc = 0
        except Cannot as e:
            print("review %s: could not check: %s" % (tool, e), file=sys.stderr)
            rc = 2
        status = max(status, rc)
    return status


if __name__ == "__main__":
    sys.exit(main())
