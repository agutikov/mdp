#!/usr/bin/env bash
# Fails if the library writes to stdout/stderr other than through the logger:
# printf-family calls, std::cout/cerr, puts, perror in src/mdp (logger.cc is
# the one place that writes a log line).
set -euo pipefail
cd "$(dirname "$0")/.."
bad=$(grep -nE '\b(printf|fprintf|puts|fputs|perror)\s*\(|std::(cout|cerr|clog)|\bstd::f?printf' src/mdp/*.cc src/mdp/*.h \
      | grep -vE '^src/mdp/logger\.(cc|h):' | grep -vE 'snprintf|vsnprintf' || true)
if [ -n "$bad" ]; then
    echo "$bad"
    echo "check_no_stdio: FAIL: library code prints directly; use the logger" >&2
    exit 1
fi
echo "check_no_stdio: ok"
