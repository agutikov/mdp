#!/usr/bin/env python3
"""report.py RUNS_DIR [--out DIR] [--orientation] [--check]: raw runs to committed tables and plots.

RUNS_DIR holds one folder per sweep, as tools/bench/run.py writes them (runs/<sweep>/<run-id>/run.json). For every sweep the
report writes, under --out (default results):

    <sweep>.md          the page: environment fingerprint, one row per point (median, min .. max, IQR, spread, repeats),
                        the comparison of the variants with a reference (ratio, noise bound, spread, "within noise"), the runs left out
    <sweep>.csv         one row per point: build commit, sweep file, repeat count, spread, fingerprint, eligible / ineligible,
                        median, min, max and quartiles of every metric
    <sweep>.runs.csv    one row per run folder: what it is, whether it counts, why not, its metrics
    <sweep>.compare.csv the comparison table
    plots/<sweep>.<kind>.plot.json + .svg      throughput, latency, cpu (and loss, rtt where the parameter is one), source and picture
    class-<class>.md    the sweeps of one class (reqresp, iops, bulk) side by side; the classes never share a table or an axis
    README.md           the index, with the rules
    report-files.txt    the files this report wrote (a file of an earlier report no longer written is removed)

A run counts only when it has no flag and no failed verdict (aggregate.py); a run taken off mains power, outside the performance
profile or with --quick is left out and listed, unless --orientation asks for it, and then everything that holds one says
"orientation only". A damaged or missing record is listed and makes the exit status 1; nothing is dropped silently.

"Within noise" uses the measured noise bound of `noise.json` (tools/bench/noise.py; --noise FILE, default the one under --out):
the bound of the sweep's class, or the larger bound of a point the file lists as noisier. Without the file the bound is the
sweep's own spread limit; --noise-bound PERCENT overrides both.

--check writes nothing: it makes the report in memory and compares it, byte for byte, with what is under --out (and the files
the manifest lists with what exists). Exit status 0 identical, 1 different or damaged records, 2 usage.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import aggregate as ag  # noqa: E402
from lib import noisebound as nz  # noqa: E402
from lib import plots, render  # noqa: E402

MANIFEST = "report-files.txt"
# folders of the runs directory that hold something else than a sweep's runs: the profile tool's jobs (tools/profile/profile.py writes
# runs/profiles/<job>/ by default; a job is not a run record and has no sweep)
NOT_SWEEPS = ("profiles",)


def sweep_names(runs_dir, wanted):
    if not os.path.isdir(runs_dir):
        raise SystemExit("report.py: %s is not a directory" % runs_dir)
    names = sorted(n for n in os.listdir(runs_dir) if not n.startswith("_") and n not in NOT_SWEEPS and os.path.isdir(os.path.join(runs_dir, n)))
    if wanted:
        missing = [w for w in wanted if w not in names]
        if missing:
            raise SystemExit("report.py: no such sweep in %s: %s" % (runs_dir, ", ".join(missing)))
        names = [n for n in names if n in wanted]
    return names


def generate(runs_dir, orientation=False, wanted=None, reference=None, bound=None, with_plots=True, svg=True, noise=None):
    """({path: bytes}, [(sweep, run, problem)], [Sweep]). `svg` False: the pictures are None (no matplotlib here)."""
    files = {}
    problems = []
    sweeps = []
    for name in sweep_names(runs_dir, wanted):
        runs = ag.read_sweep(runs_dir, name, orientation)
        if not runs:
            continue
        sw = render.Sweep(name, runs, orientation, reference, bound, noise)
        sweeps.append(sw)
        problems += [(name, f, p) for f, p in sw.problems()]
        specs = plots.specs_of(name, sw.klass, sw.param, sw.ordered) if (with_plots and sw.klass) else {}
        for kind, spec in sorted(specs.items(), key=lambda kv: plots.KINDS.index(kv[0])):
            sb = plots.canonical(spec)
            base = "plots/%s.%s" % (name, kind)
            files[base + ".plot.json"] = sb
            files[base + ".svg"] = plots.render(spec, "%s.%s.plot.json" % (name, kind), sb) if svg else None
        files[name + ".md"] = render.sweep_page(sw, [k for k in plots.KINDS if k in specs])
        files[name + ".csv"] = render.points_csv(sw)
        files[name + ".runs.csv"] = render.runs_csv(sw)
        files[name + ".compare.csv"] = render.compare_csv(sw)
    for klass in ag.CLASSES:
        mine = [sw for sw in sweeps if sw.klass == klass]
        if mine:
            files["class-%s.md" % klass] = render.class_page(klass, mine)
    files["README.md"] = render.index_page(sweeps, problems, orientation)
    return files, problems, sweeps


def manifest_of(files):
    return ("\n".join(sorted(files)) + "\n").encode()


def read(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError:
        return None


def write(out, files):
    old = read(os.path.join(out, MANIFEST))
    for rel in (old.decode().split() if old else []):
        if rel not in files and os.path.exists(os.path.join(out, rel)):
            os.remove(os.path.join(out, rel))
    for rel, data in sorted(files.items()):
        if data is None:
            continue  # a picture that could not be drawn here (no matplotlib): the one on disk stays
        path = os.path.join(out, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
    with open(os.path.join(out, MANIFEST), "wb") as f:
        f.write(manifest_of(files))


def check(out, files, svg_rendered):
    """[message] for every way `out` differs from the report just made."""
    bad = []
    for rel, data in sorted(files.items()):
        have = read(os.path.join(out, rel))
        if have is None:
            bad.append("%s: missing" % rel)
        elif data is not None and have != data:
            bad.append("%s: differs" % rel)
    if not svg_rendered:
        # no matplotlib: the pictures cannot be made again; each must still be stamped with the hash of its source
        for rel in sorted(files):
            if rel.endswith(".plot.json"):
                svg = read(os.path.join(out, rel[:-len(".plot.json")] + ".svg"))
                st = plots.stamp_of(svg) if svg else None
                if st is None or st[1] != plots.source_hash(files[rel]):
                    bad.append("%s: not stamped with the hash of %s" % (rel[:-len(".plot.json")] + ".svg", rel))
    expected = set(files) | {MANIFEST}
    old = read(os.path.join(out, MANIFEST))
    if old is None:
        bad.append("%s: missing" % MANIFEST)
    elif old != manifest_of(files):
        bad.append("%s: differs" % MANIFEST)
    for rel in (old.decode().split() if old else []):
        if rel not in expected:
            bad.append("%s: written by an earlier report, no longer produced" % rel)
    return bad


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("runs_dir", help="a folder with one folder per sweep (runs/)")
    ap.add_argument("--out", default="results", help="where the tables and plots go (default results)")
    ap.add_argument("--sweep", action="append", help="only this sweep (repeatable)")
    ap.add_argument("--orientation", action="store_true",
                    help="let runs whose only flags are the power state and the quick override into the numbers, labelled orientation only")
    ap.add_argument("--reference", help="the variant the others are compared with (default: unoptimized, else original, else tcp_framed)")
    ap.add_argument("--noise", metavar="FILE", help="the measured noise bound (tools/bench/noise.py writes it; default: noise.json under --out when it is there)")
    ap.add_argument("--noise-bound", type=float, help="percent within which a ratio is \"within noise\", for every sweep (overrides the noise file; "
                    "without both: the sweep's spread limit)")
    ap.add_argument("--no-plots", action="store_true", help="tables only")
    ap.add_argument("--check", action="store_true", help="write nothing; fail when the files under --out are not what these runs give")
    a = ap.parse_args(argv)
    version = plots.renderer_version()
    pinned = pinned_matplotlib()
    svg = (not a.no_plots) and version is not None
    if not a.no_plots and version is None:
        print("report.py: matplotlib is not installed: plots are not drawn (tools/requirements.txt)%s" %
              ("; --check compares the stamp of each picture with its source only" if a.check else ""), file=sys.stderr)
    if svg and pinned and version != pinned and a.check:
        print("report.py: matplotlib %s is installed, tools/requirements.txt pins %s: the pictures cannot be compared byte for byte" % (
            version, pinned), file=sys.stderr)
        return 1
    noise_file = a.noise or os.path.join(a.out, "noise.json")
    noise = None
    if a.noise or os.path.exists(noise_file):
        try:
            noise = nz.load(noise_file)
        except nz.NoiseError as e:
            print("report.py: %s" % e, file=sys.stderr)
            return 2
    files, problems, sweeps = generate(a.runs_dir, a.orientation, a.sweep, a.reference, a.noise_bound, not a.no_plots, svg, noise)
    if not sweeps:
        print("report.py: no run folder under %s" % a.runs_dir, file=sys.stderr)
        return 2
    for s, r, p in problems:
        print("report.py: DAMAGED %s/%s: %s" % (s, r, p), file=sys.stderr)
    if a.check:
        bad = check(a.out, files, svg or a.no_plots)
        for b in bad:
            print("report.py: %s" % b, file=sys.stderr)
        print("report: %s (%d files, %d sweeps%s)" % ("differs" if bad else "ok", len(files), len(sweeps),
                                                      ", %d damaged records" % len(problems) if problems else ""))
        return 1 if bad or problems else 0
    write(a.out, files)
    for sw in sweeps:
        print("%-34s class %-8s %d points; runs: %d used, %d excluded, %d not run, %d damaged%s" % (
            sw.name, sw.klass, len(sw.ordered), sw.counts["used"], sw.counts["excluded"], sw.counts["not run"], sw.counts["damaged"],
            "; ORIENTATION ONLY" if sw.orientation else ""))
    print("wrote %d files under %s" % (len(files) + 1, a.out))
    return 1 if problems else 0


def pinned_matplotlib():
    path = os.path.join(HERE, "..", "requirements.txt")
    try:
        with open(path) as f:
            for line in f:
                line = line.strip()
                if line.startswith("matplotlib=="):
                    return line.split("==", 1)[1].strip()
    except OSError:
        pass
    return None


if __name__ == "__main__":
    sys.exit(main())
