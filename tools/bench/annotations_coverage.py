#!/usr/bin/env python3
"""annotations_coverage.py [--check]: the annotations carry every interpretive paragraph of the baseline's stage pages.

The words of the pages `plans/m0-poc/p4-baseline/s1-results.md` .. `s8-results.md`, `bottlenecks.md` and the published `report.md` that interpret the data (every paragraph
and list item outside the tables, the code blocks and the headings) live in `tools/bench/annotations/<section>.toml`, where `suite.py check` holds them to the numbers.
This tool lists the blocks of a page that no note contains (whitespace-insensitive); `--check` exits 1 when there is one. A page that has been deleted (a finished
plan is) is not read: what it said is then the annotations' alone.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import suite_report_notes as notes  # noqa: E402

PAGES = ["s1-results", "s2-results", "s3-results", "s4-results", "s5-results", "s6-results", "s7-results", "s8-results", "bottlenecks", "report"]
DIR = os.path.join(notes.ROOT, "plans", "m0-poc", "p4-baseline")


def main(argv):
    _meta, loaded = notes.load(notes.ANNOTATIONS)
    missing, seen = 0, 0
    for page in PAGES:
        path = os.path.join(DIR, page + ".md")
        if not os.path.isfile(path):
            print("%s: page deleted, not read" % page)
            continue
        with open(path) as f:
            text = f.read()
        blocks = notes.prose_blocks(text)
        lost = notes.uncarried(text, loaded)
        seen += len(blocks)
        missing += len(lost)
        print("%s: %d blocks, %d not carried" % (page, len(blocks), len(lost)))
        for b in lost:
            print("    not carried: %s" % b.split("\n")[0][:140])
    print("annotations: %d notes; %d blocks read, %d not carried" % (len(loaded), seen, missing))
    return 1 if missing and "--check" in argv else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
