"""Shared by the collector tests: paths, a loud skip."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
COLLECT = os.path.join(ROOT, "tools", "collect")
if COLLECT not in sys.path:
    sys.path.insert(0, COLLECT)
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tests", "metrics"))


def skip(why):
    """Skip the whole test, loudly (meson reports exit status 77 as skipped)."""
    sys.stderr.write("\n" + "!" * 72 + "\nSKIPPED: %s\n" % why + "!" * 72 + "\n")
    sys.stderr.flush()
    sys.exit(77)
