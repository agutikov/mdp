# P1-S0 — Gate and baseline

**Goal.** One command runs every per-commit check, and the original
implementation is preserved as a comparison point.

## Work

1. Local tag `mdp-original` on `6e0204d`
   ([Q-004](../../decisions/Q-004-original-kept-as-tag.md)). The owner pushes it.
2. `tools/build_original.sh`: `git worktree add build/original mdp-original`,
   build it there with Meson into `build/original/build`, report the path of its
   `mdp_peer`. Idempotent. No writes outside the repo.
3. `run_tests.sh` (executable, `set -euo pipefail`) running in order:
   - configure + build with `-Dwarning_level=3`; warnings of the product's own
     code are errors (third-party headers excluded);
   - `clang-format --dry-run --Werror` over `include/ src/ tests/` with the
     existing `.clang-format`;
   - unit and integration tests via `meson test`;
   - sanitizer builds (`-Db_sanitize=address,undefined`, then `thread`) in
     `build/asan`, `build/tsan` re-running the tests;
   - `tools/release_voice.sh`;
   - every generator's `--check` (none yet; the loop exists so later ones are
     picked up from `tools/generators.list`).
4. `tools/release_voice.sh`: fails on any match in product files
   (`README.md`, `include/`, `src/`, `tests/`, `docs/`) of
   `plans/|\b(M[0-9]|P[0-9](-S[0-9]+)?|Q-[0-9]+|O-[0-9]+|F-[0-9]+|R-[0-9]+)\b|TODO\(P`
   — a case with an exempting comment is not allowed; the pattern list lives in
   `tools/release_voice.patterns`.
5. Test scaffolding per O-001 (default: Meson test executables + a ~50-line
   assertion header in `tests/`), one trivial passing test so the gate is not
   vacuous.
6. Gate honesty check: `tools/check_gate.sh` fails if a step listed in
   `.github/workflows/*` (when CI exists) is missing from `run_tests.sh`.
   Until CI exists the script prints "no remote steps" and passes.

## Files in scope

`run_tests.sh`, `tools/`, `tests/`, `meson.build`, `.gitignore`
(`build/` already ignored), `CLAUDE.md` (flip the "does not exist yet" note).

## Exit criteria

- `./run_tests.sh` passes on a clean checkout and fails when a deliberately
  bad line (plan id in `README.md`; unformatted file; sanitizer-visible bug in
  a scratch test) is introduced — each shown once, then reverted.
- `tools/build_original.sh` yields a running `mdp_peer`; two instances of it
  exchange packets on loopback (visible in their printed rates).

## Sweeps after the last edit

Full `./run_tests.sh`; the three failure injections above.
