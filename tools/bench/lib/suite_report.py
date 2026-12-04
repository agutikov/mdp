#!/usr/bin/env python3
"""suite_report.py SUBCOMMAND ...: the readers of the report phase that the manifest marks as the suite's own (`[[derive]]` entries with this reader).

  ranking PROFILES_DIR                    the bottleneck ranking: each probe pair's measured ratio, the share by thread and function (suite_report_ranking.py)
  drift START_DIR END_DIR [--noise FILE]  the reference point at the start of the suite against the end (suite_report_flags.py)
  flags RUNS_DIR [--noise FILE]           bimodal points, spread above the bound, the runs left out, points of another build (suite_report_flags.py)
  hypotheses RUNS_DIR [--noise FILE]      the evidence table of each hypothesis of the manifest (suite_report_hyp.py)
  crossovers RUNS_DIR [--noise FILE]      where the library's curve crosses a baseline's, with the interval the noise bounds allow (suite_report_hyp.py)

Common options: `--orientation` (let the runs whose only flags are the power state in, as tools/bench/report.py does), `--manifest FILE`, `--sweeps A,B` (only these),
`--data DIR` (the data directory: flags names the runs it set aside). Every subcommand prints Markdown on standard output, writes nothing and reads no clock.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.abspath(os.path.join(HERE, "..")))
from lib import suite_manifest as sm  # noqa: E402
from lib import suite_report_flags as fl, suite_report_hyp as hy, suite_report_ranking as rk  # noqa: E402


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter, epilog="\n".join(__doc__.split("\n")[2:]))
    ap.add_argument("cmd", choices=("ranking", "drift", "flags", "hypotheses", "crossovers"))
    ap.add_argument("dirs", nargs="+")
    ap.add_argument("--noise", metavar="FILE")
    ap.add_argument("--orientation", action="store_true")
    ap.add_argument("--manifest", default=sm.MANIFEST)
    ap.add_argument("--sweeps")
    ap.add_argument("--data")
    ap.add_argument("--profiles", help="the profile jobs (hypotheses: the probe rows of H3)")
    ap.add_argument("--rule-notes", action="store_true", help="ranking: the notes the profile selection rule recorded in the data directory's state (--data)")
    a = ap.parse_args(argv)
    try:
        m = sm.load(a.manifest)
    except sm.ManifestError as e:
        print("suite_report.py: the manifest is invalid:\n  " + "\n  ".join(e.errors), file=sys.stderr)
        return 2
    sweeps = [s for s in (a.sweeps or "").split(",") if s]
    for d in a.dirs:
        if not os.path.isdir(d) and not (a.cmd in ("drift", "ranking")):
            print("suite_report.py: %s is not a directory" % d, file=sys.stderr)
            return 2
    if a.cmd == "ranking":
        notes = []
        if a.rule_notes and a.data:
            import json
            try:
                with open(os.path.join(a.data, "suite.json")) as f:
                    notes = json.load(f).get("auto_notes") or []
            except (OSError, ValueError):
                pass
        print(rk.render(m, a.dirs[0], notes), end="")
    elif a.cmd == "drift":
        if len(a.dirs) != 2:
            print("suite_report.py: drift takes the start and the end directory", file=sys.stderr)
            return 2
        print(fl.drift_report(a.dirs[0], a.dirs[1], a.noise, True)[0], end="")
    elif a.cmd == "flags":
        print(fl.flags_report(a.dirs[0], a.noise, True, a.data, sweeps or None)[0], end="")
    elif a.cmd == "crossovers":
        d = next((x for x in m.derives if x["id"] == "crossovers"), None)
        print(hy.crossovers_report(a.dirs[0], sweeps or (d["sweeps"] if d else []), a.noise, True)[0], end="")
    else:
        print(hy.hypotheses_report(m, a.dirs[0], a.noise, True, a.profiles), end="")
    return 0


if __name__ == "__main__":
    sys.exit(main())
