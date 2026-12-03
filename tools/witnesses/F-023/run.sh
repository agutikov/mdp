#!/usr/bin/env bash
# F-023 witness (against the current tree): the linger case of tests/test_stop.cc, built from the committed test file with the
# flags of BUILD (default build/tsan, the build the failure was seen in), run in 6 processes at once, up to 100 runs of the case
# each. `stop(30s, 30s)` returns false although the sequence ended with the network quiet: the loop of context::stop() ends
# because quiescent() was true and the next line asks quiescent() again, which can be false by then (the peer's resent
# datagram has arrived in between). The output says whether any process saw it; the number of runs it takes depends on the host
# (about half of the processes fail within 100 runs on a loaded one). BUILD overrides the build directory; it must be built.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build/tsan}
d=$(mktemp -d /tmp/f023.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 - "$build" "$root" "$d" <<'P'
import json, shlex, subprocess, sys
build, root, d = sys.argv[1:4]
cmd = None
for e in json.load(open(build + "/compile_commands.json")):
    if e["file"].endswith("tests/test_stop.cc"):
        cmd = shlex.split(e["command"])
        cwd = e["directory"]
out = []
skip = 0
for a in cmd:
    if skip:
        skip -= 1
        continue
    if a in ("-o", "-MQ", "-MF"):
        skip = 1
        continue
    if a in ("-MD", "-fdiagnostics-color=always", "-Werror"):
        continue
    if a == "-c":
        skip = 1
        continue
    out.append(a)
out += ["-o", d + "/driver.o", "-c", root + "/tools/witnesses/F-023/driver.cc"]
subprocess.run(out, cwd=cwd, check=True)
link = ["c++", "-o", d + "/driver", d + "/driver.o", "-fsanitize=thread" if "-fsanitize=thread" in cmd else "-O0", "-pthread",
        "-Wl,-rpath," + build + "/src/mdp", build + "/src/mdp/libmdp.so", "-lspdlog", "-lfmt"]
subprocess.run(link, check=True)
P
fails=0
for i in 1 2 3 4 5 6; do
    ( "$d/driver" 100 > "$d/out.$i" 2>&1 || touch "$d/failed.$i" ) &
done
wait
grep -h 'CHECK failed' "$d"/out.* | sort | uniq -c | sed -E 's/^ +[0-9]+ //; s|^.*/tests/|tests/|; s/^/first failing check: /'
if ls "$d"/failed.* >/dev/null 2>&1; then
    echo "FAIL: stop() returned false in at least one of 6 x 100 runs of the linger case"
else
    echo "no failure in 6 x 100 runs (the race did not show on this host this time)"
fi
