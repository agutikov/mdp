# P1a-A2 — Where is the throughput gap to the original? (F-013)

**Position.** Last stage of P1a: it runs after A0, A1, A3, A4, A5 and A6, so it measures
the configuration the phase leaves (size model, checksum choice, CLI11/Glaze
peer, no leftover debug build) and its table is the phase's closing evidence.
Early obvious per-packet costs found along the way are filed as findings, not
fixed out of order.

**Goal.** Explain, then close what can be closed by parity fixes (not
optimization), the gap between `mdp-original` and the current build.

## Work

1. **Controlled comparison first** (`tools/compare_original/`): same machine, same
   governor (note it; the owner may need to change it — commands given, not run),
   same core pinning (`--cpu-*` / `taskset`), **both built `buildtype=release`**
   (the repo's meson default is `debug`; set `default_options` to release or
   document and script the benchmark build in `build/release`), 1:1 loopback,
   1 KiB, max rate, several repeats, sender and receiver pps both reported.
   Original reports wire packets/s; the current one reports wire rate and
   goodput separately (Q-003) — the comparison states which numbers are being
   compared.
2. **Decompose, one factor at a time**: checksum mode (the A5 decision versus off); stats counters; spdlog
   level `off`; per-round budget (32 data datagrams per peer per round) and the
   1 ms idle sleep (F-008); per-message allocation/copy and locking; timers/
   spurious retransmits at 0 % loss; `--outstanding`/pacing limits of the peer
   itself. `perf record` flame graphs for sender and receiver threads of both
   builds.
3. **Table**: factor → pps recovered. Fixes that restore parity (removing an
   accidental per-packet cost introduced in P1, e.g. a lock or log call in the
   hot loop, wrongly sized rounds) are made behind the existing interfaces with
   invariance tests; **anything beyond parity is listed for P5**, not done.
4. File F-013's disposition; the benchmark build type becomes a script variable,
   used by all later phases.

## Exit criteria

A committed script and its output; the table; remaining gap stated with its
cause (e.g. "reliability bookkeeping costs X %, protocol-inherent");
`regressions.md` updated if a wrong answer was found.
