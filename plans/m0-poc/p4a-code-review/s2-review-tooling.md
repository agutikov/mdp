# P4a-S2 — Review tooling

**Goal.** The review is done by tools first and by reading second, and the tools stay in the gate.

## Work

1. **Inventory what is installed** (nothing is installed by the agent): `clang-tidy`, `cppcheck`, `clang-format`,
   `clang`, `gcc` are present on this host; `include-what-you-use` is not (the include check is then a script or
   skipped by name).
2. **Compiler warnings**: a warning level for `src/` and `include/` (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion
   -Wsign-conversion -Wold-style-cast -Wnon-virtual-dtor -Woverloaded-virtual -Wnull-dereference -Wdouble-promotion
   -Wformat=2`, both compilers), as a Meson option on in the gate's builds and off for third-party includes; every
   remaining warning is fixed or localised.
3. **`clang-tidy`** with a configuration file (`.clang-tidy`): `cppcoreguidelines-*`, `bugprone-*`, `performance-*`,
   `modernize-*`, `readability-*`, `misc-*`, `cert-*` as a start; the checks that fight the project's rules
   (e.g. `readability-magic-numbers` on protocol constants, `cppcoreguidelines-pro-bounds-pointer-arithmetic` in
   the `recvmmsg` slot code, `cppcoreguidelines-avoid-non-const-global-variables` where `check_no_globals.sh`
   already rules) are listed with the reason in the file. Compile database from Meson.
4. **`cppcheck`** with `--enable=warning,style,performance,portability,unusedFunction` over `src/ include/`.
5. **Unused-symbol check** `tools/check_unused_symbols.py`: every constant, type, function, enumerator and
   configuration field defined in `src/` or `include/` is referenced somewhere else (a definition with no other
   use is an error); tested on a seeded unused constant (this is the check that would have found
   `CONFIRMATION_BATCH_SIZE`).
6. **Gate wiring**: the checks that are clean become gate steps (`run_tests.sh`, mirrored by `tools/check_gate.sh`);
   those that are not yet clean are run by the review and join the gate in S4 when they are. A check that
   cannot run on a host says "SKIPPED: ... NOT run" (gate honesty step).
7. **Baseline report**: the first full output of every tool, counts per check, in `plans/m0-poc/p4a-code-review/tool-output.md`
   (counts and the command that re-takes them; nothing in CLAUDE.md).

## Files in scope

`.clang-tidy`, `meson.build` options, `tools/check_unused_symbols.py`, `run_tests.sh`, `tools/check_gate.sh`,
`tests/`, `plans/`.

## Exit criteria

- Each tool runs from one command; the unused-symbol check fails on a seeded case; the baseline output is saved.
- No source change except warnings that are fixed trivially (a changed line is one of S4's kinds; leave it to S4).

## Sweeps after the last edit

Full gate once.
