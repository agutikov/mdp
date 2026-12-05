#!/usr/bin/env bash
# F-060 witness (against the current tree): `plan --scale quick` says that only the named subset of the profile jobs is taken at the quick scale (the others are `not selected (quick)`),
# but `run` and `all` decided each item with the full scale's rules and took every one: the owner's whole quick pass ran 31 of the 32 jobs (the heavy ones too) where the plan said 8.
# The suite runs on the fixtures of tests/bench (stand-in programs, no measurement); the stand-in profile tool logs every take.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f060.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 -I - "$root" "$d" <<'PY'
import json, os, sys
root, d = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tests", "bench"), os.path.join(root, "tools", "bench")]
import test_suite as ts
fx = ts.Fix(d, "w")
rc, out, err = fx.go("plan", "--scale", "quick", "--jobs", "1")
planned = [l.split()[1] for l in out.splitlines() if l.split() and l.split()[0].isdigit() and l.split()[1].startswith("profile-") and "not selected" not in l]
rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "1", "--group", "profile")
st = fx.state()
ran = sorted(k for k, v in st["items"].items() if k.startswith("profile-") and v["outcome"] == "ran")
print("profile jobs the quick plan selects: %d; profile jobs the quick run took: %d" % (len(planned), len(ran)))
PY
