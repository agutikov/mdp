# Libraries: adopted, audited, candidates

Source: R-15, O-020 (stage P1a-A0). Adoption beyond the first table needs the
owner's word.

## Adopted (A0)

| Library | Version here | Replaced | Where |
| --- | --- | --- | --- |
| spdlog + fmt | 1.17.0 / 12.2.0 | hand-made logger (Q-005) | library, public header |
| CLI11 | 2.7.2 | the argv loop and usage text of `mdp_peer` (`src/peer/options.cc`) | peer only |
| Glaze | 9.1.0 | hand-written JSON writers of `stats_to_json` (`src/mdp/stats.cc`) and of the peer summary (`src/peer/summary.cc`) | library `.cc` and peer only |

- Glaze needs C++23; the toolchain (GCC 16) builds it, so the project is built
  as `cpp_std=c++23`. The public headers are not changed and include neither
  Glaze nor CLI11 (the public-headers gate step proves the peer and examples
  compile with the staged copies only).
- JSON is written by reflection on the aggregate structs (`mdp::stats`, the
  peer `summary`, `source_row`); the generated schemas still come from the X-macro
  lists, and the output tests validate the written documents against them.
  Key order in `stats_to_json` now follows the struct declaration order
  (`schema`, `counters`, `io`, `gauges`, `peer_count`, `peers`); JSON objects
  are unordered, the schema does not pin it.
- Not JSON, so not Glaze: the configuration string/dictionary forms
  (`key=value` pairs; there is no JSON configuration).
- CLI11 size syntax is whole numbers with a suffix (`64`, `1KiB`, `4M`); a
  fractional size such as `1.5KiB` is refused. Durations and rates keep their
  own small parsers (no library syntax for `10s`/`50kmsg/s`), wired in as CLI11
  validators.

## Boost audit

No Boost header is adopted. Boost 1.92 is installed on the development host.

| Candidate | Code it would delete or replace | Verdict |
| --- | --- | --- |
| Boost.Asio | nothing: standalone Asio is the same library | keep standalone Asio |
| Boost.Program_options | nothing: CLI11 does the job | not needed |
| Boost.Container `flat_map`, `small_vector`, `pmr` | `std::map` keyed by id in `receiver_window.h` (`confirmed_`, `delivered_`, `rasm_`) and the peer tables in `peer.h`; allocation per entry | candidate for P5 only, after profiling shows the node allocations; justify by measured cost |
| Boost.Intrusive | `std::set` by-due/expiry indexes in `receiver_window.h`, which duplicate keys of the maps | candidate for P5 (timer indexes without node allocation) |
| Boost.CircularBuffer | `std::deque` queues in `peer.h`, `instance.h`, `sender.h` | only if a bounded queue is wanted; the deque is not a measured cost |
| Boost.Lockfree `spsc_queue` | the mutex-guarded queues between the application and the two library threads | candidate for P5 if the queue lock shows in a profile; Q-001/Q-002 forbid changing the threading model before then |

## Candidates by phase (not adopted)

| Phase | Library | For |
| --- | --- | --- |
| P2 | HdrHistogram_c | latency percentiles instead of the peer's log-linear histogram |
| P2 | perf, Tracy | profiling of the throughput gap and later stages |
| P5 | Google Benchmark | microbenchmarks (checksum, containers, serialization) |
| P5 | abseil flat hash maps, Boost.Container flat maps | message and peer tables |
| P5 | mimalloc / jemalloc / tcmalloc through `LD_PRELOAD` | allocator comparison without code changes |
| any | Catch2 or doctest, RapidCheck | test framework and property tests (O-001 default: none; the repository has its own `check.h` and property tests) |
| wire parser | libFuzzer (compiler runtime) | fuzzing `wire.cc` and the reassembly path |
| checksums | xxHash, CRC32C (hardware instruction or a small library) | A5 compares the algorithms; the field stays in the header |
