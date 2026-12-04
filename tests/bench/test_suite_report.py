#!/usr/bin/env python3
"""test_suite_report.py: the benchmark suite's processing phase (`suite.py report`, `compare`, `check`'s annotation problems), held on a made-up data directory
(tests/bench/make_suite_fixture.py) and a made-up set of notes (tests/bench/fixtures/suite_annotations). Nothing reads a clock or the speed of the machine.

  * golden: the report of the fixture directory equals tests/bench/golden/suite_report/ (every file but the pictures, which `report --check` holds to their
    sources) with the manifest's hash left out; `--update-golden` writes it. The same directory in another place gives the same bytes; `report --check` accepts it
    and fails on an edited table, an edited page, a file that is not part of the report; nothing of `aside/` and no flagged run is in a number
  * the anomaly detectors on seeded defects: a bimodal point, an ineligible run, a run left out for its flag, a point of another build, a drift between the
    two reference points; the crossover and its interval; every file carries the label that the data records; a directory with no label is refused
  * the notes: a note whose number moved, whose row is gone, whose section does not exist, a finding that is closed or has no witness is STALE and `check` fails
    with ANNOTATION; a note of a sweep that did not run is neither shown nor checked; another build shows no notes; a number with no source row fails `check`
  * the quick scale: a directory taken at it carries `QUICK SCALE: not results; ...` on every page, derives no noise bound from its takes, shows no notes, is not compared with a
    full-scale set unless `--across-scales`; a directory taken with `--jobs` names the jobs in its label, pages and state section, shows no note, and is compared only with a set taken the same way
  * `compare`: the same set is inside its bound; a scaled sweep is outside; sets in different states are left out (and compared with --across-states); an input that
    is not a result set exits 2; a committed results folder is one side

Counts, names and exit statuses only.
"""
import contextlib
import csv
import io
import json
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, HERE)
import make_suite_fixture as fx  # noqa: E402
sys.path.insert(0, os.path.join(ROOT, "tools"))
import check_links  # noqa: E402
import suite  # noqa: E402
from lib import suite_manifest as sm, suite_report_notes as notes  # noqa: E402


ANN = os.path.join(HERE, "fixtures", "suite_annotations")
GOLDEN = os.path.join(HERE, "golden", "suite_report")
failures = []
checks = [0]


def check(cond, what):
    checks[0] += 1
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


def main_(*args):
    """(exit status, stdout, stderr) of suite.main(args)."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            rc = suite.main(list(args))
        except SystemExit as e:
            rc = e.code if isinstance(e.code, int) else 2
    return rc, out.getvalue(), err.getvalue()


def tree(base, pictures=False):
    out = {}
    for dp, _d, files in os.walk(base):
        for f in files:
            if f.endswith(".svg") and not pictures:
                continue
            p = os.path.join(dp, f)
            with open(p, "rb") as fh:
                out[os.path.relpath(p, base)] = fh.read()
    return out


def normal(files, m):
    """The manifest's hash is the one thing of the report that moves with an edit of the manifest: it is left out of the golden."""
    h = m.hash[:12].encode()
    return {k: v.replace(h, b"<MANIFEST>") for k, v in files.items()}


def read(path):
    with open(path) as f:
        return f.read()


def write(path, text):
    with open(path, "w") as f:
        f.write(text)


def rows(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


# ---------------------------------------------------------------------------------------------------------------------------------- golden

def test_golden(tmp, update):
    m = sm.load()
    d = fx.build(os.path.join(tmp, "a"))
    rc, out, err = main_("report", d, "--annotations", ANN)
    check(rc == 0 and "check of the data directory: ok" in out, "report over the fixture: exit %d: %s" % (rc, (out + err)[-500:]))
    made = normal(tree(os.path.join(d, "report")), m)
    if update:
        shutil.rmtree(GOLDEN, ignore_errors=True)
        for k, v in made.items():
            p = os.path.join(GOLDEN, k)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as fh:
                fh.write(v)
        print("golden written: %d files" % len(made))
    have = tree(GOLDEN)
    bad = sorted(k for k in set(made) | set(have) if made.get(k) != have.get(k))
    check(not bad, "the report equals the golden (%d files differ: %s)" % (len(bad), bad[:6]))
    # every relative link of the report's pages resolves (report.md is the sections' pages in one: its links are one level up from theirs)
    rep = os.path.join(d, "report")
    dead = [(os.path.relpath(f, rep), n, t) for f in [os.path.join(rep, x) for x in ("report.md", "ranking.md", "annotations.md")]
            + [os.path.join(rep, "sections", x) for x in sorted(os.listdir(os.path.join(rep, "sections")))] for n, t in check_links.broken_links(f)]
    check(not dead, "every relative link of report.md, ranking.md, annotations.md and sections/ resolves: %s" % dead[:5])
    check(len(made) > 60 and "report.md" in made and "annotations.md" in made and "ranking.md" in made, "the report has its files: %d" % len(made))
    sections = sorted(os.path.splitext(n)[0] for n in os.listdir(os.path.join(d, "report", "sections")))
    check(sections == sorted(s["id"] for s in m.sections), "a page per section id of the manifest: %s" % sections)
    pics = [k for k in tree(os.path.join(d, "report"), pictures=True) if k.endswith(".svg")]
    check(len(pics) >= 8 and all(os.path.exists(os.path.join(d, "report", k[:-4] + ".plot.json")) for k in pics), "every plot is an svg with its json source: %d" % len(pics))
    check(all(os.path.exists(os.path.join(d, "report", "tables", s + ext)) for s in ("msgsize_iops", "reqresp_outstanding_mtu9000") for ext in (".csv", ".md")),
          "the tables are csv and markdown")
    # the same directory elsewhere gives the same bytes; --check accepts, and says what differs
    e = os.path.join(tmp, "elsewhere", "b")
    shutil.copytree(d, e)
    shutil.rmtree(os.path.join(e, "report"))
    rc, _o, _e = main_("report", e, "--annotations", ANN)
    check(rc == 0 and tree(os.path.join(e, "report")) == tree(os.path.join(d, "report")), "the same directory in another place gives the same report")
    rc, out, err = main_("report", d, "--annotations", ANN, "--check")
    check(rc == 0 and "report: ok" in out, "--check accepts what report wrote: exit %d %s" % (rc, err[-300:]))
    table = os.path.join(d, "report", "tables", "cores_iops.md")
    original = read(table)
    write(table, original + "edited\n")
    rc, out, err = main_("report", d, "--annotations", ANN, "--check")
    check(rc == 1 and "tables/cores_iops.md" in err and "differs" in out, "--check fails on an edited table and names it: exit %d %s" % (rc, err[-300:]))
    write(table, original)
    page = os.path.join(d, "report", "sections", "primary.md")
    original = read(page)
    write(page, original.replace("behind", "ahead", 1) if "behind" in original else original + "x")
    rc, _o, err = main_("report", d, "--annotations", ANN, "--check")
    check(rc == 1 and "sections/primary.md" in err, "--check fails on an edited page: exit %d" % rc)
    write(page, original)
    write(os.path.join(d, "report", "extra.md"), "x")
    rc, _o, err = main_("report", d, "--annotations", ANN, "--check")
    check(rc == 1 and "extra.md" in err, "--check fails on a file that is not part of the report: exit %d" % rc)
    os.remove(os.path.join(d, "report", "extra.md"))
    rc, _o, _e = main_("report", d, "--annotations", ANN, "--check")
    check(rc == 0, "--check accepts again once the edits are undone")
    # the label of every number is the one the data records
    label = "orientation only, profile=balanced, governor=powersave"
    unlabelled = [k for k, v in tree(os.path.join(d, "report")).items() if k.endswith(".md") and label.encode() not in v and not k.startswith("tables/")]
    check(unlabelled == [], "every page, derived file and the report carry the label: %s" % unlabelled)
    check(label in read(os.path.join(d, "report", "report.md")).split("\n", 6)[2] or label in read(os.path.join(d, "report", "report.md"))[:600], "report.md opens with the label")
    return d


# ------------------------------------------------------------------------------------------------------------------------------ the detectors

def test_detectors(d):
    flags = read(os.path.join(d, "report", "derived", "anomaly-flags.md"))
    check("`reqresp_outstanding_mtu9000/tcp_framed/16`: bimodal: 6 repeats in two clusters, 3 around" in flags, "the bimodal point is flagged")
    check("excluded: verdict_failed: integrity" in flags and "unoptimized.outstanding=16.r3" in flags, "the ineligible run (a failed verdict) is listed as left out")
    check("excluded: dirty_tree" in flags and "still flagged after the retake, left out" in flags, "the run flagged dirty_tree is left out and listed as still flagged")
    check("set aside and taken again (`aside/`)" in flags, "the set-aside run is listed")
    check("`msgsize_bulk/unoptimized/1MiB`: runs of build fedcba987654" in flags, "the point of another build is flagged")
    check("No point has a spread above its bound" in flags or "None: no point has a spread above its bound." in flags, "no other point is spread above the bound")
    drift = read(os.path.join(d, "report", "derived", "drift-guard.md"))
    check("the machine drifted" in drift and "did not drift beyond the bound" in drift and "Verdict: the machine drifted at 64B." in drift, "the drift between the two reference points is flagged at 64B and not at 1KiB")
    # the runs left out are in no number, aside/ is read by nothing
    point = [r for r in rows(os.path.join(d, "report", "tables", "reqresp_outstanding_mtu9000.csv")) if r["variant"] == "udp_mmsg" and r["value"] == "64"][0]
    check(point["runs_used"] == "4" and point["runs_excluded"] == "1", "the flagged run is not in the median: used %s excluded %s" % (point["runs_used"], point["runs_excluded"]))
    point = [r for r in rows(os.path.join(d, "report", "tables", "reqresp_outstanding_mtu9000.csv")) if r["variant"] == "unoptimized" and r["value"] == "16"][0]
    check(point["runs_used"] == "4" and point["runs_excluded"] == "1", "the ineligible run is not in the median: used %s excluded %s" % (point["runs_used"], point["runs_excluded"]))
    everything = " ".join(v.decode() for v in tree(os.path.join(d, "report")).values())
    check("flagged-twin" in flags and "aside" in everything, "aside/ is named, as set aside, and nothing is read from it")
    # crossovers: with an interval, between the two points around the sign change
    cross = read(os.path.join(d, "report", "derived", "crossovers.md"))
    m = re.search(r"\| unoptimized against tcp_framed \| between 64 and 256 \| ([0-9.]+) \| ([0-9.]+) \.\. ([0-9.]+) \(clipped", cross)
    check(m is not None and 64 < float(m.group(1)) < 256 and float(m.group(2)) <= float(m.group(1)) <= float(m.group(3)), "the crossover is between 64 and 256 and inside its interval: %s" % str(m and m.groups()))
    check("no crossover is computed" in cross, "a parameter with words among its values has no crossover")
    # every number the section pages print is a row of tables/
    src = json.load(open(os.path.join(d, "report", "sources.json")))
    check(len(src) > 20 and all({"section", "sweep", "variant", "value", "column", "text"} <= set(s) for s in src), "sources.json ties %d numbers to rows" % len(src))
    check(main_("check", d, "--annotations", ANN)[0] == 0, "check accepts the report's directory")
    hyp = read(os.path.join(d, "report", "derived", "hypotheses.md"))
    check("not tested" in hyp, "a hypothesis whose rows did not run is `not tested`")
    rank = read(os.path.join(d, "report", "ranking.md"))
    check("No profile job in this directory: nothing to rank." in rank, "no profile folder: the ranking says there is nothing to rank")
    check("(orientation only" in cross or "orientation only, profile=balanced" in cross, "the crossovers carry the label")
    state = read(os.path.join(d, "report", "sections", "state.md"))
    check("5ad1091fd181" in state and "library tree unchanged" in state and "fixture-gcc" in state, "the state section names the build, its reference and the compiler")
    check("every" in read(os.path.join(d, "report", "sections", "notrun.md")), "the not-run section lists what is outside the suite")
    # every command of the page: a number can be re-taken
    prim = read(os.path.join(d, "report", "sections", "primary.md"))
    check("Re-take: `python3 tools/bench/run.py reqresp_outstanding_mtu9000" in prim, "a table carries its re-take command")


# -------------------------------------------------------------------------------------------------------------------------------- annotations

def with_notes(tmp, name, edit):
    """A copy of the fixture notes with `edit(text) -> text` applied to primary.toml; its path."""
    d = os.path.join(tmp, name)
    shutil.copytree(ANN, d)
    p = os.path.join(d, "primary.toml")
    write(p, edit(read(p)))
    return d


def test_annotations(tmp, d):
    ann = read(os.path.join(d, "report", "annotations.md"))
    check("6 notes: 4 shown, 0 STALE, 2 not shown." in ann, "four notes shown, two (of a sweep that did not run) not shown: %s" % ann.split("\n")[4])
    check("The library is behind framed TCP" in read(os.path.join(d, "report", "sections", "primary.md")), "a section note is printed at the head of its section")
    table = read(os.path.join(d, "report", "sections", "primary.md"))
    check("The datagram baseline reaches 87 thousand" in table, "a row note is printed under the sweep's table")
    check("This note depends on a sweep that did not run" not in everything(d), "a note of a sweep that did not run is not shown")
    # a number that moved: STALE, printed, check fails with ANNOTATION
    stale = with_notes(tmp, "stale", lambda t: t.replace("written_against = 86750.094", "written_against = 99000.0"))
    rc, out, err = main_("check", d, "--annotations", stale)
    check(rc == 1 and "ANNOTATION" in out and "udp-at-16" in out, "check fails with ANNOTATION on a note whose number moved: exit %d: %s" % (rc, out[-400:]))
    rc, out, err = main_("report", d, "--out", os.path.join(tmp, "stale_report"), "--annotations", stale)
    page = read(os.path.join(tmp, "stale_report", "sections", "primary.md"))
    check("STALE" in page and "The datagram baseline reaches" in page, "the stale note is printed, marked STALE, not dropped")
    check("1 STALE" in read(os.path.join(tmp, "stale_report", "annotations.md")), "annotations.md counts the stale note")
    # inside the tolerance: still current
    near = with_notes(tmp, "near", lambda t: t.replace("written_against = 86750.094", "written_against = 88000.0"))
    rc, out, _e = main_("check", d, "--annotations", near)
    check(rc == 0, "a number within the noise bound of its row is current: exit %d" % rc)
    # a row that is gone from a sweep that ran
    gone = with_notes(tmp, "gone", lambda t: t.replace('row = "reqresp_outstanding_mtu9000/udp_mmsg/16"', 'row = "reqresp_outstanding_mtu9000/udp_mmsg/17"'))
    rc, out, _e = main_("check", d, "--annotations", gone)
    check(rc == 1 and "ANNOTATION" in out, "check fails when the row of a note is gone from a sweep that ran: exit %d" % rc)
    # a section that does not exist
    nosec = with_notes(tmp, "nosec", lambda t: t.replace('section = "primary"', 'section = "primery"'))
    rc, out, _e = main_("check", d, "--annotations", nosec)
    check(rc == 1 and "ANNOTATION" in out, "check fails on a note whose section does not exist: exit %d" % rc)
    # a malformed file
    bad = with_notes(tmp, "malformed", lambda t: t + '\n[[note]]\nid = "reading"\nsection = "primary"\ntext = "twice"\n')
    rc, out, err = main_("check", d, "--annotations", bad)
    check(rc == 1 and "ANNOTATION" in out and "reading" in out, "check fails on a note id used twice: exit %d" % rc)
    # findings: closed, no witness, open with a witness
    state = notes.findings_state()
    opened = sorted(k for k, (o, w) in state.items() if o and w)
    closed = sorted(k for k, (o, w) in state.items() if not o)
    nowit = sorted(k for k, (o, w) in state.items() if o and not w)
    check(bool(opened) and bool(closed), "the register has open findings with a witness and closed ones")
    add = lambda f: (lambda t: t + '\n[[note]]\nid = "fnote"\nfinding = "%s"\ntext = "A finding."\n' % f)
    rc, out, _e = main_("check", d, "--annotations", with_notes(tmp, "fopen", add(opened[0])))
    check(rc == 0, "a note of an open finding with a witness is current: exit %d: %s" % (rc, out[-300:]))
    rc, out, _e = main_("check", d, "--annotations", with_notes(tmp, "fclosed", add(closed[0])))
    check(rc == 1 and "ANNOTATION" in out, "a note of a finding that is no longer open is stale: exit %d" % rc)
    if nowit:
        rc, out, _e = main_("check", d, "--annotations", with_notes(tmp, "fnowit", add(nowit[0])))
        check(rc == 1 and "ANNOTATION" in out, "a note of a finding with no witness is stale: exit %d" % rc)
    rc, out, _e = main_("check", d, "--annotations", with_notes(tmp, "fnone", add("F" + "-999999")))
    check(rc == 1 and "ANNOTATION" in out, "a note of a finding the register does not have is stale: exit %d" % rc)
    dep = lambda f: (lambda t: t.replace('sweeps = ["reqresp_cores"]', 'sweeps = ["reqresp_cores"]\nfindings = ["%s"]' % f))
    rc, out, _e = main_("check", d, "--annotations", with_notes(tmp, "dclosed", dep(closed[0])))
    check(rc == 1 and "ANNOTATION" in out, "a section note that relies on a closed finding is stale: exit %d" % rc)
    # a note whose sweep did not run is neither shown nor checked, even when it would be stale
    nr = with_notes(tmp, "notrun", lambda t: t.replace("written_against = 1.0", "written_against = 5.0"))
    rc, out, _e = main_("check", d, "--annotations", nr)
    check(rc == 0, "a note of a sweep that did not run is not checked: exit %d" % rc)
    # another build: no notes shown, none checked
    other = os.path.join(tmp, "other_build")
    shutil.copytree(d, other)
    shutil.rmtree(os.path.join(other, "report"))
    doc = json.load(open(os.path.join(other, "suite.json")))
    doc["build"]["reference"] = {"commit": "1" * 40, "library_tree_same": True}
    write(os.path.join(other, "suite.json"), json.dumps(doc))
    rc, out, _e = main_("check", other, "--annotations", stale)
    check(rc == 0, "a directory of another build: the notes written for the baseline are not checked: exit %d: %s" % (rc, out[-200:]))
    rc, out, _e = main_("report", other, "--annotations", ANN)
    page = read(os.path.join(other, "report", "sections", "primary.md"))
    check(rc == 0 and "The library is behind framed TCP" not in page and "not shown" in read(os.path.join(other, "report", "annotations.md")),
          "a directory of another build shows no notes and says so: exit %d" % rc)
    doc["build"]["reference"] = {"commit": REF, "library_tree_same": False}
    write(os.path.join(other, "suite.json"), json.dumps(doc))
    rc, out, _e = main_("report", other, "--annotations", ANN)
    check(rc == 0 and "The library is behind framed TCP" not in read(os.path.join(other, "report", "sections", "primary.md")), "a library tree that changed since the reference shows no notes")
    # a number of the report with no source row
    broken = os.path.join(tmp, "nosource")
    shutil.copytree(d, broken)
    p = os.path.join(broken, "report", "tables", "msgsize_iops.csv")
    with open(p, newline="") as f:
        rd = list(csv.reader(f))
    keep = [r for r in rd if not (len(r) > 4 and r[4] == "udp_mmsg" and r[3] == "64B")]
    with open(p, "w", newline="") as f:
        csv.writer(f, lineterminator="\n").writerows(keep)
    rc, out, _e = main_("check", broken, "--annotations", ANN)
    check(rc == 1 and "SOURCE" in out and "msgsize_iops/udp_mmsg/64B" in out, "check fails with SOURCE on a generated number whose row is gone from tables/: exit %d: %s" % (rc, out[-300:]))


REF = fx.REFERENCE


def everything(d):
    return " ".join(v.decode(errors="replace") for v in tree(os.path.join(d, "report")).values())


# -------------------------------------------------------------------------------------------------------------------------------- refusals

def test_refusals(tmp, d):
    nl = fx.build(os.path.join(tmp, "nolabel"), label=False)
    rc, out, err = main_("report", nl)
    check(rc == 2 and "no label" in err and not os.path.exists(os.path.join(nl, "report")), "a directory that records no label is refused (exit 2), nothing written: %s" % err[:200])
    rc, _o, err = main_("report", os.path.join(tmp, "nothing"))
    check(rc == 2, "a folder that is no data directory: exit 2")
    nt = os.path.join(tmp, "notakes")
    shutil.copytree(d, nt)
    shutil.rmtree(os.path.join(nt, "report"))
    shutil.rmtree(os.path.join(nt, "noise", "take-c"))
    rc, out, err = main_("report", nt, "--annotations", ANN)
    check("not derived" in read(os.path.join(nt, "report", "sections", "noise.md")), "without a take the noise bound is said not derived (exit %d)" % rc)
    given = os.path.join(tmp, "given.json")
    shutil.copy(os.path.join(d, "report", "noise.json"), given)
    rc, out, err = main_("report", nt, "--annotations", ANN, "--noise", given)
    check(rc == 0 and "given" in read(os.path.join(nt, "report", "sections", "noise.md")), "--noise uses a bound as given and says so (exit %d)" % rc)
    rc, _o, err = main_("report", d, "--noise", os.path.join(tmp, "missing.json"))
    check(rc == 2, "--noise of a missing file: exit 2")
    empty = os.path.join(tmp, "empty")
    shutil.copytree(d, empty)
    shutil.rmtree(os.path.join(empty, "report"))
    shutil.rmtree(os.path.join(empty, "runs"))
    rc, out, err = main_("report", empty, "--annotations", ANN)
    check(rc == 0 and "no sweep" in read(os.path.join(empty, "report", "sections", "primary.md")).lower(), "a directory with no runs: the sections say so (exit %d)" % rc)


# ----------------------------------------------------------------------------------------------------------------------------------- compare

def scaled_copy(src, dst, sweep, factor):
    shutil.copytree(src, dst)
    p = os.path.join(dst, "report", "tables", sweep + ".csv")
    with open(p, newline="") as f:
        rd = list(csv.DictReader(f))
        names = list(rd[0].keys())
    for r in rd:
        for k in ("primary_median",):
            r[k] = repr(float(r[k]) * factor)
    with open(p, "w", newline="") as f:
        w = csv.DictWriter(f, names, lineterminator="\n")
        w.writeheader()
        w.writerows(rd)


def test_compare(tmp, d):
    rc, out, _e = main_("compare", d, d)
    check(rc == 0 and "0 outside" in out and re.search(r"\d+ compared", out), "a set against itself: every point inside the bound (exit %d)" % rc)
    b = os.path.join(tmp, "scaled")
    scaled_copy(d, b, "msgsize_iops", 1.2)
    rc, out, _e = main_("compare", d, b)
    check(rc == 1 and "## Points outside the bound" in out and "msgsize_iops/" in out and "reqresp_cores" not in out.split("## Every compared point")[0].split("Points outside the bound")[-1],
          "a scaled sweep is outside the bound, the others are not (exit %d)" % rc)
    target = os.path.join(tmp, "compare.md")
    rc, out, _e = main_("compare", d, b, "--out", target)
    check(rc == 1 and os.path.isfile(target) and "Ratio = B's median over A's" in read(target), "--out writes the comparison")
    small = os.path.join(tmp, "small")
    scaled_copy(d, small, "msgsize_iops", 1.02)
    rc, _o, _e = main_("compare", d, small)
    check(rc == 0, "a change inside the noise bound is not outside it (exit %d)" % rc)
    # another power state: left out unless asked
    other = os.path.join(tmp, "otherstate")
    shutil.copytree(d, other)
    for f in os.listdir(os.path.join(other, "report", "tables")):
        if f.endswith(".csv") and not f.endswith(".runs.csv") and not f.endswith(".compare.csv"):
            p = os.path.join(other, "report", "tables", f)
            write(p, read(p).replace("governor powersave", "governor performance"))
    rc, out, _e = main_("compare", d, other)
    check(rc == 0 and "not compared because their states differ" in out and " 0 compared" in out, "points in different states are left out and counted (exit %d)" % rc)
    rc, out, _e = main_("compare", d, other, "--across-states")
    check(rc == 0 and " 0 compared" not in out, "--across-states compares them (exit %d)" % rc)
    # a committed results folder is one side; a folder that is none is exit 2
    res = os.path.join(HERE, "fixtures", "results")
    rc, out, err = main_("compare", res, res)
    check(rc == 0 and "0 outside" in out, "a results folder against itself (exit %d): %s" % (rc, err[-200:]))
    rc, out, err = main_("compare", d, res)
    check(rc in (0, 1) and "label:" in out, "a data directory against a results folder is a comparison (exit %d)" % rc)
    rc, _o, err = main_("compare", d, os.path.join(tmp, "nothing"))
    check(rc == 2 and "not a directory" in err, "an input that is not a result set: exit 2: %s" % err[:120])
    rc, _o, err = main_("compare", d, os.path.join(tmp, "nolabel"))
    check(rc == 2, "a data directory with no report yet: exit 2: %s" % err[:160])
    # a result set whose table has no median at a point: counted, not compared
    nm = os.path.join(tmp, "nomedian")
    shutil.copytree(d, nm)
    p = os.path.join(nm, "report", "tables", "cores_iops.csv")
    with open(p, newline="") as f:
        rd = list(csv.DictReader(f))
        names = list(rd[0].keys())
    rd[0]["primary_median"] = ""
    with open(p, "w", newline="") as f:
        w = csv.DictWriter(f, names, lineterminator="\n")
        w.writeheader()
        w.writerows(rd)
    rc, out, _e = main_("compare", d, nm)
    check(rc == 0 and "1 with no median on a side" in out, "a point with no median on a side is counted, not compared (exit %d)" % rc)


# ---------------------------------------------------------------------------------------------------------------------------------- ranking

def profile_job(base, name, stat, takes=1, loose_threads=None):
    """A profile folder with the fields the ranking reads: the counter window's data datagram rate (the same in every take unless `stat` is a list)."""
    for k in range(takes):
        suffix = "" if k == 0 else ".r%d" % (k + 1)
        d = os.path.join(base, name + suffix)
        os.makedirs(d, exist_ok=True)
        rate = stat[k] if isinstance(stat, list) else stat
        doc = {"window_rates": {"stat": rate}, "threads_counters_window": [{"process": "resp", "thread": "recv", "busy": 0.5, "user": 0.3, "system": 0.2}],
               "threads_top": {"resp/recv": {"samples": 100, "self": [["frame_a", 40.0], ["frame_b", 10.0]]}}}
        with open(os.path.join(d, "profile.json"), "w") as f:
            json.dump(doc, f)


def test_ranking(tmp):
    from lib import suite_report_ranking as rk
    m = sm.load()
    pdir = os.path.join(tmp, "profiles")
    # the one-way loss pair: the probe is 4 times the base (takes 1000, 1100, 900: median 1000); the request/response pair 1.2 times; a job in no pair
    profile_job(pdir, "loss_oneway_1pct", [1000.0, 1100.0, 900.0], takes=3)
    profile_job(pdir, "loss_oneway_1pct_timeout20ms", [4000.0, 4100.0, 3900.0], takes=3)
    profile_job(pdir, "reqresp_open1024", 500.0)
    profile_job(pdir, "reqresp_open1024_delivered1", 600.0)
    profile_job(pdir, "auto-reqresp_loss-1", 10.0)
    text = rk.render(m, pdir)
    check("| 1 | B-4 | `reqresp_open1024` -> `reqresp_open1024_delivered1`" in text and "| 2 | B-2 | `loss_oneway_1pct`" in text, "the pair of the primary workload ranks first even with the smaller factor")
    check("| `loss_oneway_1pct` -> `loss_oneway_1pct_timeout20ms`" in text and "4 times | 3, 3 | no |" in text, "a pair is the ratio of the medians over the takes (3 takes each)")
    check("| `auto-reqresp_loss-1` | auto | resp/recv | 0.50 | frame_a 40.0; frame_b 10.0 |" in text, "a job in no pair is listed with its busiest thread and marked auto")
    check("Command: `python3 tools/bench/lib/suite_report.py ranking <DATA>/profiles`" in text, "the ranking carries its command")
    empty = rk.render(m, os.path.join(tmp, "noprofiles"))
    check("nothing to rank" in empty, "no profile job: nothing to rank")


# ---------------------------------------------------------------------------------------------------------------------------------- the quick scale

def test_quick_scale(tmp, d):
    """A directory taken at the quick scale: its label says so on every page, the noise bound is not derived from its takes, the notes written against full numbers
    are not shown, the report is the same bytes again, `check` works, and it is never compared with a full-scale set unless `--across-scales` says so."""
    q = os.path.join(tmp, "quick")
    shutil.copytree(d, q)
    shutil.rmtree(os.path.join(q, "report"))
    with open(os.path.join(q, "suite.json")) as f:
        doc = json.load(f)
    label = "QUICK SCALE: not results; orientation only, profile=balanced, governor=powersave"
    doc["scale"], doc["label"] = "quick", label
    with open(os.path.join(q, "suite.json"), "w") as f:
        json.dump(doc, f)
    rc, out, err = main_("report", q, "--annotations", ANN)
    check(rc == 0 and os.path.isfile(os.path.join(q, "report", "report.md")), "report of a quick-scale directory (exit %d): %s" % (rc, (out + err)[-300:]))
    files = tree(os.path.join(q, "report"))
    unlabelled = [k for k, v in files.items() if k.endswith(".md") and label.encode() not in v and not k.startswith("tables/")]
    check(unlabelled == [], "every page, derived file and the report carry the quick label: %s" % unlabelled)
    report = read(os.path.join(q, "report", "report.md"))
    check("scale quick" in report and "| scale of the suite | quick" in read(os.path.join(q, "report", "sections", "state.md")), "the report and its state section name the scale")
    check(not os.path.exists(os.path.join(q, "report", "noise.json")) and "QUICK SCALE" in read(os.path.join(q, "report", "derived", "noise-bound.md")),
          "no noise bound is derived from quick takes, and the report says why")
    check("Note `" not in report and "STALE" not in report, "the notes written against full numbers are not shown at the quick scale")
    rc, out, err = main_("report", q, "--annotations", ANN, "--check")
    check(rc == 0 and "report: ok" in out, "--check accepts the quick report (exit %d): %s" % (rc, err[-200:]))
    rc, out, err = main_("report", q, "--annotations", ANN, "--noise", os.path.join(d, "report", "noise.json"))
    check(rc == 0 and os.path.isfile(os.path.join(q, "report", "noise.json")) and "given" in read(os.path.join(q, "report", "derived", "noise-bound.md")),
          "a bound taken from a full directory can be given with --noise (exit %d)" % rc)
    rc, text = check_text(q)
    check("scale quick" in text.split("\n")[0] and QUICK_LABEL in text.split("\n")[0], "check names the scale and carries the label: %s" % text.split("\n")[0][:200])
    # never compared with a full-scale set, unless asked
    rc, _o, err = main_("compare", d, q)
    check(rc == 2 and "--across-scales" in err, "a full-scale set against a quick one is refused (exit %d): %s" % (rc, err[:160]))
    rc, _o, err = main_("compare", q, d)
    check(rc == 2 and "--across-scales" in err, "the other way round too (exit %d)" % rc)
    rc, out, _e = main_("compare", d, q, "--across-scales")
    check(rc in (0, 1) and "Taken differently: A is of the full scale, B is of the quick scale" in out, "--across-scales compares them and marks the comparison (exit %d)" % rc)
    rc, out, _e = main_("compare", q, q)
    check(rc == 0 and "0 outside" in out, "two quick sets are compared as any (exit %d)" % rc)
    rc, _o, err = main_("compare", os.path.join(HERE, "fixtures", "results"), q)
    check(rc == 2 and "--across-scales" in err, "a committed results folder is a full-scale set (exit %d)" % rc)


def test_parallel(tmp, d):
    """A directory taken with `--jobs 3` (a quick one): the label names the jobs next to the scale on every page, the state section says how the items ran, the notes are not
    shown, the report is the same bytes again, `check` names the jobs, and it is never compared with a set taken another way unless `--across-scales` says so."""
    q, p = os.path.join(tmp, "quick-seq"), os.path.join(tmp, "quick-par")
    for dst in (q, p):
        shutil.copytree(d, dst)
        shutil.rmtree(os.path.join(dst, "report"))
    label = "QUICK SCALE: not results; orientation only, profile=balanced, governor=powersave"
    plabel = "QUICK SCALE: not results; PARALLEL x3: not results; orientation only, profile=balanced, governor=powersave"
    for dst, lab, extra in ((q, label, {}), (p, plabel, {"jobs": 3, "jobs_requested": 3, "lanes": [[2, 3], [4, 5], [6, 7]], "lane_cores": 2})):
        with open(os.path.join(dst, "suite.json")) as f:
            doc = json.load(f)
        doc["scale"], doc["label"] = "quick", lab
        doc.update(extra)
        with open(os.path.join(dst, "suite.json"), "w") as f:
            json.dump(doc, f)
    rc, out, err = main_("report", p, "--annotations", ANN)
    check(rc == 0, "report of a directory taken in parallel (exit %d): %s" % (rc, (out + err)[-300:]))
    files = tree(os.path.join(p, "report"))
    unlabelled = [k for k, v in files.items() if k.endswith(".md") and plabel.encode() not in v and not k.startswith("tables/")]
    check(unlabelled == [], "every page, derived file and the report carry the label with the jobs: %s" % unlabelled)
    state = read(os.path.join(p, "report", "sections", "state.md"))
    check("jobs 3" in read(os.path.join(p, "report", "report.md")) and "| jobs | 3: items taken at the same time" in state and "2,3; 4,5; 6,7" in state,
          "the report and its state section say the jobs and the lanes")
    check("Note `" not in read(os.path.join(p, "report", "report.md")), "the notes written against full numbers are not shown")
    rc, out, err = main_("report", p, "--annotations", ANN, "--check")
    check(rc == 0 and "report: ok" in out, "--check accepts the parallel report (exit %d): %s" % (rc, err[-200:]))
    rc, text = check_text(p)
    head = text.split("\n")[0]
    check("jobs 3" in head and "PARALLEL x3: not results" in head, "check names the jobs and carries the label: %s" % head[:200])
    main_("report", q, "--annotations", ANN)
    rc, _o, err = main_("compare", q, p)
    check(rc == 2 and "in parallel (x3)" in err and "--across-scales" in err, "a sequential quick set against a parallel one is refused (exit %d): %s" % (rc, err[:200]))
    rc, out, _e = main_("compare", p, q, "--across-scales")
    check(rc in (0, 1) and "Taken differently: A is of the quick scale in parallel (x3), B is of the quick scale" in out, "--across-scales compares them and marks it (exit %d)" % rc)
    rc, out, _e = main_("compare", p, p)
    check(rc == 0 and "0 outside" in out, "two parallel sets are compared as any (exit %d)" % rc)


def test_validation_off(tmp, d):
    """The validation checks off by default: their outcome is explicit, `check` and the report accept it, and the report says the environment was not judged (state row, the section
    `env`, the item counts); the same directory with the seven taken says `taken` and lists their output; the noise bound does not read them."""
    m = sm.load()
    checks_ = [i["id"] for i in m.items if i["kind"] == "validate"]
    e = os.path.join(tmp, "validation-off")
    shutil.copytree(d, e, ignore=shutil.ignore_patterns("report"))
    doc = json.loads(read(os.path.join(e, "suite.json")))
    for i in checks_:
        doc["items"][i] = {"outcome": sm.NOT_RUN_OFF, "text": "not run (off by default: --with-validate)"}
    write(os.path.join(e, "suite.json"), json.dumps(doc, indent=1) + "\n")
    rc, text = check_text(e)
    check(rc == 0 and text.count("not run (off by default: --with-validate)") == 7 and "7 not run (off by default)" in text and "run --resume %s --with-validate" % e in text,
          "check accepts the seven items that are off, lists them, and says how they are taken (exit %d): %s" % (rc, text[-500:]))
    rc, out, err = main_("report", e, "--annotations", ANN)
    check(rc == 0 and "check of the data directory: ok" in out, "the report of a directory with the validation off is written and its check is ok (exit %d): %s" % (rc, (out + err)[-300:]))
    state = read(os.path.join(e, "report", "sections", "state.md"))
    env = read(os.path.join(e, "report", "sections", "env.md"))
    check("| validation of the harness | **not taken**: 7 of 7 checks `not run (off by default: --with-validate)`, 0 ran;" in state and "was not validated" in state,
          "the state section says the validation was not taken and what was not judged")
    check("7 not run (off by default)" in state, "the state section counts the outcome")
    check("Not run: `validate-placement`" in env and "No validation output in this directory." not in env and "--with-validate" in env, "the section env says which checks were not run and how to take them")
    check(read(os.path.join(e, "report", "sections", "noise.md")) == read(os.path.join(d, "report", "sections", "noise.md"))
          and tree(os.path.join(e, "report", "tables")) == tree(os.path.join(d, "report", "tables")), "the noise section and the tables are the same bytes with the checks off or not: they do not read them")
    rc, out, err = main_("report", e, "--annotations", ANN, "--check")
    check(rc == 0, "the report of the directory with the validation off is reproducible (--check, exit %d)" % rc)
    # the checks taken: the row says so and the listing of their output is back
    t = os.path.join(tmp, "validation-on")
    shutil.copytree(d, t, ignore=shutil.ignore_patterns("report"))
    doc = json.loads(read(os.path.join(t, "suite.json")))
    os.makedirs(os.path.join(t, "validate"), exist_ok=True)
    for i in checks_:
        doc["items"][i] = {"outcome": sm.RAN, "attempts": 1}
        write(os.path.join(t, "validate", i.split("-", 1)[1] + ".txt"), "PASS: fixture\n")
    write(os.path.join(t, "suite.json"), json.dumps(doc, indent=1) + "\n")
    rc, out, err = main_("report", t, "--annotations", ANN)
    state = read(os.path.join(t, "report", "sections", "state.md"))
    env = read(os.path.join(t, "report", "sections", "env.md"))
    check(rc == 0 and "| validation of the harness | taken: all 7 checks ran" in state and "Not run:" not in env and "`validate/placement.txt`: PASS: fixture" in env,
          "with the seven taken the report says so and lists their output (exit %d)" % rc)


def check_text(data):
    rc, out, _e = main_("check", data, "--annotations", ANN)
    return rc, out


QUICK_LABEL = "QUICK SCALE: not results"


def main():
    update = "--update-golden" in sys.argv
    with tempfile.TemporaryDirectory(prefix="suite-report-test-") as tmp:
        d = test_golden(tmp, update)
        test_detectors(d)
        test_annotations(tmp, d)
        test_refusals(tmp, d)
        test_validation_off(tmp, d)
        test_compare(tmp, d)
        test_quick_scale(tmp, d)
        test_parallel(tmp, d)
        test_ranking(tmp)
    if failures:
        print("test_suite_report: %d of %d checks FAILED" % (len(failures), checks[0]))
        return 1
    print("test_suite_report: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
