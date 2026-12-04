#!/usr/bin/env bash
# F-051 witness (against the current tree): the commands of the suite's `build` item (tools/bench/suite.toml) that start `ninja` (they build a directory they do not
# set up) are run in an empty scratch directory, the state of a host that has never configured that directory (build/ is git-ignored: a fresh checkout and a host
# whose build/alloc was never made are alike). The item fails on such a host although the other two commands, which set their directories up, pass.
# Takes a second. Everything goes to a scratch directory that is removed.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f051.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 -I - "$root" "$d" <<'PY'
import os, subprocess, sys
root, d = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tools", "bench"), os.path.join(root, "tools", "bench", "lib")]
from lib import suite_manifest as sm
m = sm.load()
item = next(i for i in m.items if i["id"] == "build")
bare = [c for c in item["commands"] if c.split()[0] == "ninja"]
if not bare:
    print("commands of the build item that build a directory without setting it up: none")
for c in bare:
    r = subprocess.run(["bash", "-c", c], cwd=d, capture_output=True, text=True)
    print("%s in a tree without that directory: exit %d" % (c, r.returncode))
PY
