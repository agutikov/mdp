#!/usr/bin/env bash
# The mutations of the verification tests (tests/mutation) exist only in a -Dmutations=true build.
#
#   tools/check_no_mutations.sh DEFAULT_BUILD_DIR [MUTATION_BUILD_DIR]
#
# 1. In the sources, every use of a mutation (`mutation::active(`) is inside `#ifdef MDP_MUTATIONS`, and the macro is
#    named only by the mutation headers, the call sites and the build files.
# 2. In the default build (mdp_peer, the library, the peer's static library) neither the variable MDP_MUTATION nor the
#    name of any mutation occurs: no mutation code was compiled in.
# 3. With a second directory: the same strings DO occur in the mutation build, so the check in 2 can tell the two apart.
set -euo pipefail
cd "$(dirname "$0")/.."
default=${1:?usage: check_no_mutations.sh DEFAULT_BUILD_DIR [MUTATION_BUILD_DIR]}
mutant=${2:-}

# 1. sources
allowed='^(src/mdp/mutation\.h|src/peer/mutation\.h|src/mdp/receiver\.cc|src/mdp/context\.cc|src/peer/payload\.cc|meson\.build|meson_options\.txt|tools/check_no_mutations\.sh)$'
stray=$(grep -rl 'MDP_MUTATION' src include meson.build meson_options.txt tools/check_no_mutations.sh 2>/dev/null | grep -Ev "$allowed" || true)
if [ -n "$stray" ]; then
    echo "check_no_mutations: FAIL: MDP_MUTATION named outside the allowed files:" >&2
    echo "$stray" >&2
    exit 1
fi
bad=$(awk '
    FNR == 1 { inside = 0 }
    /^#ifdef MDP_MUTATIONS/ { inside = 1; next }
    /^#endif/ { inside = 0; next }
    /mutation::active\(/ && !inside && FILENAME !~ /mutation\.h$/ { print FILENAME ":" FNR ": " $0 }
' $(find src -name '*.cc' -o -name '*.h'))
if [ -n "$bad" ]; then
    echo "$bad" >&2
    echo "check_no_mutations: FAIL: a mutation outside #ifdef MDP_MUTATIONS" >&2
    exit 1
fi
names=$(grep -rhoE 'mutation::active\("[a-z_]+"\)' src | sed -E 's/.*\("([a-z_]+)"\)/\1/' | sort -u)
if [ -z "$names" ]; then
    echo "check_no_mutations: FAIL: no mutation found in src (the check is blind)" >&2
    exit 1
fi

binaries() {
    for f in src/peer/mdp_peer src/mdp/libmdp.so src/peer/libmdp_peer_core.a; do
        [ -f "$1/$f" ] || { echo "check_no_mutations: $1/$f not built" >&2; exit 2; }
        echo "$1/$f"
    done
}

# 2. the default build has none (the strings are read whole: grep -q would end the pipe early and fail under pipefail)
for f in $(binaries "$default"); do
    text=$(strings -a "$f")
    for s in MDP_MUTATION $names; do
        if grep -qF -- "$s" <<<"$text"; then
            echo "check_no_mutations: FAIL: $f contains '$s'" >&2
            exit 1
        fi
    done
done

# 3. the mutation build has them all
if [ -n "$mutant" ]; then
    for s in MDP_MUTATION $names; do
        found=0
        for f in $(binaries "$mutant"); do
            if grep -qF -- "$s" <<<"$(strings -a "$f")"; then found=1; fi
        done
        if [ $found -eq 0 ]; then
            echo "check_no_mutations: FAIL: '$s' is in no binary of $mutant (the check cannot tell the builds apart)" >&2
            exit 1
        fi
    done
fi
echo "check_no_mutations: ok ($(echo $names | wc -w) mutations: $(echo $names | tr '\n' ' '))"
