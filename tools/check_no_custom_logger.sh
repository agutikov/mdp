#!/usr/bin/env bash
# Fails if the library carries logging code of its own: logging is spdlog's.
# No logger source file, no level enum, no sink class or sink callback, no
# log-line formatting or log-file opening in src/mdp or the public headers.
set -euo pipefail
cd "$(dirname "$0")/.."
rc=0
if ls src/mdp/logger.* >/dev/null 2>&1; then
    echo "check_no_custom_logger: FAIL: src/mdp/logger.* exists" >&2
    rc=1
fi
bad=$(grep -nE '(^|[[:space:]])enum( class)?[[:space:]]+\w*(log|level|severity)\w*|class[[:space:]]+\w*(logger|sink)\w*|struct[[:space:]]+\w*sink\w*|MDP_LOG|MDP_TRACE_LOG|fopen[[:space:]]*\(|gmtime_r|localtime_r' \
      src/mdp/*.cc src/mdp/*.h include/mdp/*.h || true)
if [ -n "$bad" ]; then
    echo "$bad"
    echo "check_no_custom_logger: FAIL: hand-made logging code; use spdlog" >&2
    rc=1
fi
[ $rc -eq 0 ] && echo "check_no_custom_logger: ok"
exit $rc
