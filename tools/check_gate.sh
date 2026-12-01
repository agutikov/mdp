#!/usr/bin/env bash
# Fails if a step named in CI workflows is missing from run_tests.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
shopt -s nullglob
wf=(.github/workflows/*)
if [ ${#wf[@]} -eq 0 ]; then
    echo "check_gate: no remote steps"
    exit 0
fi
rc=0
# A CI step is a line "run: ./something" or "run: tools/something".
while read -r cmd; do
    if ! grep -qF -- "$cmd" run_tests.sh; then
        echo "check_gate: step '$cmd' in CI is missing from run_tests.sh" >&2
        rc=1
    fi
done < <(grep -hoE 'run:[[:space:]]+(\./|tools/)[^ ]+' "${wf[@]}" \
         | sed -E 's/run:[[:space:]]+//' | grep -v '^\./run_tests.sh$' || true)
[ $rc -eq 0 ] && echo "check_gate: ok"
exit $rc
