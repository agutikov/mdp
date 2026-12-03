#!/usr/bin/env bash
# Fails if a product file names the process (plan, decision, ledger ids).
set -euo pipefail
cd "$(dirname "$0")/.."
pattern=$(grep -v '^#' tools/release_voice.patterns | head -n1)
files=()
for p in README.md include src tests docs; do
    [ -e "$p" ] && files+=("$p")
done
if grep -rnIE "$pattern" "${files[@]}"; then
    echo "release_voice: FAIL: product files mention the process" >&2
    exit 1
fi
echo "release_voice: ok"
