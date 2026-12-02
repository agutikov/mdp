#!/usr/bin/env bash
# Fails if the library (include/, src/mdp/) contains traffic generation: the
# synthetic load belongs to the programs that use the library (src/peer/), which
# produce it only through the public send().
set -euo pipefail
cd "$(dirname "$0")/.."
bad=$(grep -rniE 'generate_load|load_target|load_messages|load_remaining|number_of_load|payload_pattern|0xAB\b' include src/mdp || true)
if [ -n "$bad" ]; then
    echo "$bad"
    echo "check_no_traffic_generation: FAIL: the library generates traffic" >&2
    exit 1
fi
echo "check_no_traffic_generation: ok"
