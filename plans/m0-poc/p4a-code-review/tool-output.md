# Review tools: baseline output (P4a-S2)

The first full output of every review tool, taken on the library and peer sources as P4a-S2 found them (`src/` and
`include/` of commit f392d7e; the stage changes no source). Every finding is saved, one per line
(`file:line:column: [check] message`), in [tool-output/](tool-output/); a finding is counted once per place and
message, however many units see it.

Re-take everything (after `meson setup build`; exit status 1 as long as there are findings):

```
python3 tools/review.py all --save plans/m0-poc/p4a-code-review/tool-output
```

## Tools on this host

| Check | Tool | One command | Full output |
| --- | --- | --- | --- |
| Compiler warnings | g++ 16.2.1, clang++ 23.1.5 (meson option `src_warnings=review`; each compiler as built and with `-Dmdp_trace=true -Dmutations=true`, the findings of both) | `tools/review.py warnings` | [g++](tool-output/warnings-g++.txt), [clang++](tool-output/warnings-clang++.txt) |
| Core Guidelines and others | clang-tidy, LLVM 23.1.5, [`.clang-tidy`](../../../.clang-tidy), the units of `src/` | `tools/review.py tidy` | [tidy](tool-output/tidy.txt) |
| cppcheck | 2.22.0, `warning,style,performance,portability,unusedFunction` over `src/ include/` | `tools/review.py cppcheck` | [cppcheck](tool-output/cppcheck.txt) |
| Unused symbols | `tools/check_unused_symbols.py` (libclang 23 python bindings) | `tools/review.py unused`, or the script itself | [unused](tool-output/unused.txt) (with the symbols only `tests/` uses) |
| Includes | `include-what-you-use` is **not installed: skipped by name**. clang-tidy's `misc-include-cleaner` does the check | `tools/review.py tidy` | in [tidy](tool-output/tidy.txt) |
| Format | clang-format 23.1.5 (already a gate step) | `./run_tests.sh` | |
| Shell scripts | `shellcheck` is **not installed: not run** | | |

## What the gate holds from this stage on

| Step of `./run_tests.sh` | Holds | Not yet held (S4) |
| --- | --- | --- |
| every build, `-Dsrc_warnings=gate` | `src/` with g++: `-Wall -Wextra -Wpedantic -Wnon-virtual-dtor -Woverloaded-virtual -Wdouble-promotion -Wformat=2`, as errors | `-Wshadow -Wconversion -Wsign-conversion -Wold-style-cast` (list `src_warnings_open` of `meson.build`) |
| `tools/review.py warnings --gate` | the same with clang++, and `-Wnull-dereference` | |
| `tools/review.py tidy --gate` | every enabled check without a finding below | the checks of the table below (`tools/review.toml`) |
| `tools/review.py cppcheck --gate` | every enabled id without a finding below | the ids of the table below (`tools/review.toml`) |
| `tests/review/test_review_tools.py` | the unused-symbol check on seeded cases, the gate logic of `tools/review.py` | the unused-symbol check on the tree itself (13 findings below) |

A flag or check leaves the open list in the commit that removes its last finding; for clang-tidy and cppcheck the
gate fails while a listed check has none. The gate compares check names, not counts: a new finding of an open check
passes. A tool that is missing, or a clang-tidy or cppcheck of another version than `tools/review.toml` names, is
skipped by name. `tools/check_gate.sh` needed no change (it compares CI workflows, of which there are none, with
`run_tests.sh`).

## Compiler warnings

| Flag | g++ | clang++ |
| --- | ---: | ---: |
| `-Wsign-conversion` | 56 | 54 |
| `-Wshadow` | 12 | 5 |
| `-Wconversion` | 6 | |
| `-Wimplicit-int-float-conversion` (part of `-Wconversion`) | | 3 |
| `-Wshorten-64-to-32` (part of `-Wconversion`) | | 2 |
| `-Wold-style-cast` | 3 | 3 |
| **in `src/` and `include/`** | **77** (12 files) | **67** (9 files) |
| `-Wnull-dereference` inside Asio's headers (third party, not counted) | 3 | |

No finding of `-Wall -Wextra -Wpedantic -Wnon-virtual-dtor -Woverloaded-virtual -Wdouble-promotion -Wformat=2`, and
none of `-Wnull-dereference` in the tree. g++ raises that last one from its optimizer inside Asio's headers, which
being system headers does not silence, so the g++ builds of the gate leave it out ([O-128](../../owner-ledger.md)).

## clang-tidy

Enabled: `bugprone-*`, `cert-*`, `cppcoreguidelines-*`, `misc-*`, `modernize-*`, `performance-*`, `readability-*`.
1919 findings of 69 checks in 46 files.

| Findings | Check |
| ---: | --- |
| 475 | `misc-include-cleaner` |
| 344 | `cppcoreguidelines-avoid-magic-numbers` |
| 297 | `misc-const-correctness` |
| 74 | `bugprone-signed-bitwise` |
| 71 | `modernize-use-scoped-lock` |
| 69 | `modernize-use-nodiscard` |
| 59 | `readability-implicit-bool-conversion` |
| 53 | `cppcoreguidelines-macro-usage` |
| 46 | `modernize-use-designated-initializers` |
| 37 | `misc-use-anonymous-namespace` |
| 33 | `readability-uppercase-literal-suffix` |
| 25 | `readability-math-missing-parentheses` |
| 25 | `readability-redundant-member-init` |
| 24 | `cppcoreguidelines-pro-type-vararg` |
| 22 | `performance-enum-size` |
| 18 | `cert-err33-c` |
| 18 | `cppcoreguidelines-pro-bounds-array-to-pointer-decay` |
| 18 | `readability-isolate-declaration` |
| 17 | `modernize-use-std-print` |
| 15 | `modernize-avoid-c-arrays` |
| 12 | `cppcoreguidelines-init-variables` |
| 12 | `readability-container-contains` |
| 12 | `readability-function-cognitive-complexity` |
| 11 | `bugprone-easily-swappable-parameters` |
| 11 | `modernize-use-ranges` |
| 10 | `cppcoreguidelines-special-member-functions` |
| 10 | `readability-trailing-comma` |
| 9 | `modernize-use-auto` |
| 9 | `readability-avoid-nested-conditional-operator` |
| 6 | `modernize-macro-to-enum` |
| 5 | `misc-use-internal-linkage` |
| 5 | `modernize-use-emplace` |
| 5 | `readability-use-concise-preprocessor-directives` |
| 4 | `bugprone-implicit-widening-of-multiplication-result` |
| 4 | `bugprone-macro-parentheses` |
| 4 | `bugprone-narrowing-conversions` |
| 4 | `cppcoreguidelines-missing-std-forward` |
| 3 | `cppcoreguidelines-avoid-const-or-ref-data-members` |
| 3 | `performance-faster-string-find` |
| 3 | `performance-prefer-single-char-overloads` |
| 2 | `bugprone-random-generator-seed` |
| 2 | `bugprone-unchecked-optional-access` |
| 2 | `cppcoreguidelines-owning-memory` |
| 2 | `cppcoreguidelines-pro-type-member-init` |
| 2 | `modernize-avoid-c-style-cast` |
| 2 | `modernize-use-integer-sign-comparison` |
| 2 | `modernize-use-starts-ends-with` |
| 2 | `readability-simplify-boolean-expr` |
| 1 each | `bugprone-misplaced-widening-cast`, `bugprone-unchecked-string-to-number-conversion`, `bugprone-unused-return-value`, `cppcoreguidelines-prefer-member-initializer`, `cppcoreguidelines-pro-type-reinterpret-cast`, `misc-no-recursion`, `modernize-deprecated-headers`, `modernize-loop-convert`, `modernize-pass-by-value`, `modernize-return-braced-init-list`, `modernize-use-nullptr`, `performance-inefficient-vector-operation`, `performance-unnecessary-value-param`, `readability-container-data-pointer`, `readability-inconsistent-declaration-parameter-name`, `readability-make-member-function-const`, `readability-named-parameter`, `readability-redundant-nested-if`, `readability-redundant-parentheses`, `readability-use-anyofallof`, `readability-use-std-min-max` |

### Checks turned off, and what they would report

The reasons are in `.clang-tidy` (the choice is [O-129](../../owner-ledger.md)). Eight more entries there are second
names of checks that stay on, and `misc-non-private-member-variables-in-classes` ignores classes whose members are all
public. Counts of the six that are no second names, re-taken with:

```
python3 tools/review.py tidy --save build/review/disabled --checks='-*,modernize-use-trailing-return-type,readability-identifier-length,cppcoreguidelines-pro-bounds-pointer-arithmetic,cppcoreguidelines-avoid-non-const-global-variables,cppcoreguidelines-pro-bounds-constant-array-index,cppcoreguidelines-pro-bounds-avoid-unchecked-container-access'
```

| Findings | Check turned off |
| ---: | --- |
| 742 | `readability-identifier-length` |
| 515 | `modernize-use-trailing-return-type` |
| 172 | `cppcoreguidelines-pro-bounds-avoid-unchecked-container-access` |
| 49 | `cppcoreguidelines-pro-bounds-pointer-arithmetic` |
| 38 | `cppcoreguidelines-pro-bounds-constant-array-index` |
| 1 | `cppcoreguidelines-avoid-non-const-global-variables` |

`cppcoreguidelines-pro-bounds-pointer-arithmetic` is off everywhere, though its stated reason is the datagram and
slot code: its findings outside that code are in the re-take above and are S3's to read.

## cppcheck

102 findings of 12 ids in 22 files.

| Findings | Id |
| ---: | --- |
| 28 | `unusedFunction` |
| 23 | `shadowFunction` |
| 18 | `uninitMemberVarNoCtor` |
| 14 | `useStlAlgorithm` |
| 5 | `shadowMember` |
| 4 | `constVariableReference` |
| 3 | `passedByValue` |
| 2 | `constParameterReference` |
| 2 | `cstyleCast` |
| 1 | `constVariablePointer` |
| 1 | `duplicateAssignExpression` |
| 1 | `variableScope` |

`unusedFunction` and the unused-symbol check answer different questions. cppcheck sees `src/` and `include/` only, so
a function of the public interface that only a test or a tool calls is "never used" to it; and it matches by name, so
it misses an unused overload or a function named like a used one (both `mdp::to_string` overloads of the table below,
`peer::stream_state::complete`). For "unused" the unused-symbol check is the one to cite. To become clean in S4,
`unusedFunction` needs either its suppressions or to be dropped in favour of that check.

## Unused symbols

13 unused symbols; 28 more that only `tests/` uses (not a failure; listed in the saved output).

| Symbol | Place | Note |
| --- | --- | --- |
| `CONFIRMATION_BATCH_SIZE` | `src/mdp/protocol.h:5` | the case R-26(a) names |
| `mdp::wire::flag_cancelled` | `src/mdp/wire.h:45` | |
| `mdp::config::peer_start_heartbeat_timeout` | `include/mdp/config.h:248` | a key documented as reserved: accepted and stored, read by nothing |
| `mdp::config::max_confirmation_delay` | `include/mdp/config.h:251` | the same |
| `mdp::to_string(message_status)` | `include/mdp/messages.h:103` | public header |
| `mdp::to_string(record_kind)` | `include/mdp/stats.h:366` | public header |
| `mdp_peer::announce_watermark` | `src/mdp/peer.h:131` | |
| `mdp::reassembly_budget::max_bytes` | `src/mdp/receiver_window.h:72` | |
| `mdp::reassembly_budget::max_messages` | `src/mdp/receiver_window.h:73` | |
| `mdp::receiver_window::next_due` | `src/mdp/receiver_window.h:201` | |
| `peer::verdict_document::verdict_schema` | `src/peer/verdicts.h:145` | **not dead**: Glaze writes it into the verdict document by reflection, which names no field; needs a mark (`unused-symbol-ok`) |
| `peer::stream_state::complete` | `src/peer/verifier.h:54` | |
| `peer::verifier::sources_seen` | `src/peer/verifier.h:88` | |

What the check does not see (S3 reads for these): symbols that only refer to each other; what becomes unused once the
13 are gone (run it again after each removal); a field that is written and never read (a write is a use). Where
libclang resolves no symbol it goes by name, which can hide an unused one: members named in dependent template code,
and `tools/witnesses/F-006/two_instances.cc`, which does not parse with the library's flags.

## Not covered by any of the above

- clang-tidy analyses the units as `build/` compiles them: the code of `-Dmdp_trace=true` and `-Dmutations=true` is
  compiled for warnings and read by the unused-symbol check, not by clang-tidy.
- Headers of `include/mdp/` are seen through the units of `src/` that include them: what a compiler reports only for
  an instantiation is missing for a template no unit of `src/` instantiates.
- `tests/`, `examples/` and `tools/` are outside the review checks (the build's own `-Werror` stays).
