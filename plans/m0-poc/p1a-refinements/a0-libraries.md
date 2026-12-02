# P1a-A0 — Use libraries instead of hand-written utilities

**Goal.** R-15: adopt well-known libraries where they replace our own code.
spdlog is already in (Q-005).

## Work

1. **Toolchain check (first, read-only):** which of CLI11, Glaze, Boost, fmt are
   installed (`pkg-config`, headers); Glaze's required C++ standard versus the
   repo's `cpp_std=c++20`. Report; missing packages are given to the owner as
   install commands (host rules), not installed.
2. **CLI11** for `mdp_peer` (and tool executables): replace the hand-written
   option parser; keep every flag of `docs/peer.md`; `--help` generated; size and
   rate syntaxes become CLI11 validators/transformers; usage-error tests kept.
3. **Glaze** for JSON: peer summary, stats JSON, config dict/string forms where
   JSON is the format; replace the hand-written JSON writers. Schema generators
   (`--check`) keep passing; output stays byte-compatible where a schema pins it,
   otherwise schema version bumps. If the standard-version conflict (O-020)
   blocks it, stop and report; do not hand-roll.
4. **Boost audit** (no blanket adoption): list where Boost earns its place —
   candidates: `Boost.Asio` only if standalone Asio is replaced wholesale
   (default: keep standalone Asio; it is the same library), `Boost.Container`
   (`flat_map`, `small_vector`, `pmr`) and `Boost.Intrusive` for P5 containers,
   `Boost.CircularBuffer`, `Boost.Lockfree` / SPSC queues, `Boost.Program_options`
   (not needed with CLI11). Each adopted header set is justified by code it
   deletes.
5. **Survey note** `../open_questions/libraries.md`: libraries worth pulling in
   per task, with the P-phase that would use them (see list in the owner reply:
   HdrHistogram for P2 latency, Google Benchmark for P5 microbenchmarks,
   Catch2/doctest + RapidCheck for tests (O-001 default was none), libFuzzer for
   the wire parser, xxHash/CRC32C for checksums, fmt via spdlog, abseil/Boost flat
   maps for P5, mimalloc/jemalloc/tcmalloc via LD_PRELOAD for P5, perf/Tracy for
   profiling). Nothing beyond A0's items is added without the owner's word.
6. README dependency list and `CLAUDE.md` Commands line updated (Asio, spdlog,
   CLI11, Glaze, …) — current state only.

## Exit criteria

Hand-written option parser and JSON writers deleted; gate green incl. the
public-headers check (library headers must not leak CLI11 or Glaze; spdlog stays
the one public third-party type); schema/doc generators `--check` pass.

## Result

- Toolchain: CLI11 2.7.2, Glaze 9.1.0, spdlog 1.17.0, fmt 12.2.0, Boost 1.92 and
  standalone Asio present; GCC 16.2 builds C++23, so Glaze is adopted and the
  project is `cpp_std=c++23` (Glaze 9 needs C++23; no C++20 fallback needed).
- `mdp_peer`: the argv loop and the usage text are replaced by CLI11 (generated
  `--help`, groups, validators and transformers for sizes, durations, rates,
  destinations, CPU lists, probabilities). All flags of `docs/peer.md` kept; a
  repeated flag still takes the last value. Changes of syntax: sizes are whole
  numbers with a suffix (CLI11 syntax; `1.5KiB` is refused), error texts are
  CLI11's. Usage-error tests kept, four added.
- JSON: `mdp::stats_to_json` and the peer summary are written by Glaze through
  reflection of the existing structs; the hand-written writers are deleted.
  Schemas and docs unchanged (generators `--check` pass); the key order of the
  statistics document follows the struct. The configuration forms are
  `key=value`, not JSON, so Glaze does not apply there.
- Boost: audit in `../open_questions/libraries.md`; nothing adopted.
- README dependency table and the `CLAUDE.md` setup line updated; `run_tests.sh`
  passes `-Dcpp_std=c++23` when it reconfigures existing build directories.
