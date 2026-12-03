#!/usr/bin/env bash
# F-035 witness (against the current tree): the test `stop_sequence` (tests/test_stop.cc) built with ASan/UBSan, run by itself in a loop
# until it fails or MAX runs (default 200) have passed. It fails intermittently with `CHECK failed: stop_result` (a.stop(30s, 30s)
# returned false although the peer's watermark passed everything). The failure is rare (one in 40 to 60 runs seen), so a loop that does
# not fail reports "not reproduced"; the line printed on failure is the check's, without the run's number. Each run takes about 3.5 s.
# Needs the sanitizer build the gate makes (build/asan); the script builds it if it is absent.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$root"
[ -x build/asan/tests/test_stop ] || { meson setup build/asan -Dbuildtype=debug -Dwarning_level=3 -Db_sanitize=address,undefined -Db_lundef=false >/dev/null 2>&1; ninja -C build/asan tests/test_stop >/dev/null 2>&1; }
max=${MAX:-200}
for _ in $(seq 1 "$max"); do
    if ! out=$(build/asan/tests/test_stop 2>&1); then
        grep -o 'CHECK failed: [a-z_]*' <<<"$out" | head -1
        exit 0
    fi
done
echo "not reproduced in $max runs"
