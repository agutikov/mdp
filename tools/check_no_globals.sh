#!/usr/bin/env bash
# Fails if a library object file defines mutable static-storage data:
# any symbol in .data/.bss (including function-local statics and guard
# variables). Statics that come from the Asio headers (error categories,
# service ids, call-stack anchors) and the compiler's exception-personality
# reference are not state of the library and are ignored. Constants (.rodata, .data.rel.ro), thread_local data
# (.tdata/.tbss) and code are fine.
#
# Usage: tools/check_no_globals.sh [object-dir ...]
# Default: the objects of the library target in build/.
set -euo pipefail
cd "$(dirname "$0")/.."

dirs=("$@")
[ ${#dirs[@]} -gt 0 ] || dirs=(build/src/mdp/libmdp.so.p)

objs=()
for d in "${dirs[@]}"; do
    while IFS= read -r -d '' f; do objs+=("$f"); done < <(find "$d" -name '*.o' -print0)
done
if [ ${#objs[@]} -eq 0 ]; then
    echo "check_no_globals: no object files in ${dirs[*]} (build first)" >&2
    exit 2
fi

bad=$(for o in "${objs[@]}"; do
    nm --format=sysv --demangle --defined-only "$o" |
        awk -F'|' -v obj="$o" '
            {
                gsub(/^ +| +$/, "", $1); sec = $7; gsub(/^ +| +$/, "", sec);
                if ($1 ~ /asio::/ || $1 ~ /^DW\.ref\./) next;
                if (sec ~ /^\.(data|bss)(\.|$)/ && sec !~ /^\.data\.rel\.ro/) {
                    print obj ": " $1 "  [" sec "]"
                }
            }'
done)

if [ -n "$bad" ]; then
    echo "$bad"
    echo "check_no_globals: FAIL: mutable static-storage data in the library" >&2
    exit 1
fi
echo "check_no_globals: ok (${#objs[@]} objects)"
