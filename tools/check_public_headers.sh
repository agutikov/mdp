#!/usr/bin/env bash
# Fails if mdp_peer or an example is compiled with the repository's include/
# directory instead of the staged copy of the public headers
# (build/include/mdp/*.h, the only header directory they may see besides
# their own), or if the staged copy differs from include/mdp.
set -euo pipefail
cd "$(dirname "$0")/.."
db=build/compile_commands.json
[ -f "$db" ] || { echo "check_public_headers: $db missing (build first)" >&2; exit 2; }
python3 - "$db" <<'PY'
import json, os, sys
root = os.getcwd()
bad = []
seen = 0
for e in json.load(open(sys.argv[1])):
    f = os.path.normpath(os.path.join(e["directory"], e["file"]))
    rel = os.path.relpath(f, root)
    if not (rel.startswith("src/peer/") or rel.startswith("examples/")):
        continue
    seen += 1
    cmd = e.get("command") or " ".join(e["arguments"])
    for tok in cmd.split():
        if tok.startswith("-I"):
            d = os.path.normpath(os.path.join(e["directory"], tok[2:]))
            allowed = (os.path.join(root, "build", "include"), os.path.join(root, os.path.dirname(rel)))
            if d not in allowed and not d.startswith(os.path.join(root, "build", os.path.dirname(rel))):
                bad.append("%s: -I%s" % (rel, tok[2:]))
if seen == 0:
    bad.append("no src/peer or examples compile commands found")
if bad:
    print("\n".join(bad))
    sys.exit(1)
PY
for h in include/mdp/*.h; do
    cmp -s "$h" "build/include/mdp/$(basename "$h")" || { echo "check_public_headers: staged copy of $h differs" >&2; exit 1; }
done
echo "check_public_headers: ok"
