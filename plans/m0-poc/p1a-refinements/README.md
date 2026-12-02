# P1a — Refinements after P1

**Source:** the owner's P1a notes (rulings R-14…R-17, findings F-012/F-013,
ledger O-020…O-024). Planned only; **nothing starts without the owner's word.**
Runs after P1-S9 closes P1 and before P2, because P2 measures what P1a leaves.

**Goal.** Make the PoC peer and library pleasant and honest to measure:
standard libraries instead of hand-written utilities, a simpler size model,
a justified checksum, an explained throughput gap to the original, and a design
note for the buffer layout the owner has in mind.

## Stages (sequential, one subagent each, own commits on the phase branch)

| Stage | Brief | Result |
| --- | --- | --- |
| [A0](a0-libraries.md) | Library adoption: CLI11, Glaze, Boost audit; survey of other useful libraries | `mdp_peer` on CLI11; JSON via Glaze; dependency list in README |
| [A1](a1-peer-bind.md) | `mdp_peer` binds 0.0.0.0, auto-selects a port from 9000 | no `--listen` needed |
| [A3](a3-restart.md) | F-012: second sender run drops to rate 0 | witness, cause, disposition (O-024) |
| [A3b](a3b-incarnation.md) | Incarnation (pid + timestamp) in every confirmation; F-012 fix (O-024 ruled) | restart recognised, no false confirmation |
| [A4](a4-size-model.md) | Block/packet/message size model (R-16, O-021) | fewer, derived size options |
| [A5](a5-checksum.md) | What the checksum protects (O-022) | analysis, cost, decision applied |
| [A6](a6-buffer-design.md) | Header/payload iovec layout, app headers, multi-message commands (R-17, O-023) | design note with worked layouts; no code |
| [A2](a2-throughput-gap.md) | F-013: where do 40× go? controlled comparison, profile, parity fixes | explained gap, release build for benchmarks |

**Execution order: A0, A1, A3, A4, A3b, A5, A6, then A2 last.** Stage ids are sticky and
keep their names; only the order changes. A2 closes the phase because it measures
the finished configuration (new size model, checksum decision, CLI11/Glaze peer)
against the original. A5 therefore measures the checksum algorithms' own cost in
a microbenchmark instead of waiting for A2. A3 may need an owner ruling before
any fix (protocol change).

## Rules for the phase

- Q-001/Q-002 still hold: protocol concept, two threads, mmsg backend; no
  optimization beyond restoring parity with the original (F-013).
- Each wrong answer: register row + witness first, own commit; fix moves it to
  `regressions.md`.
- Spdlog, `mdp::buffer`/spans, no byte vectors stay in force.
- Wire changes (A4, A5) are listed in `../p1-refactor/wire-changes.md` and
  `docs/protocol.md`.

## Exit criteria

1. `./run_tests.sh` and the heavy suite green on the last commit.
2. `mdp_peer` starts with no arguments (listening on 0.0.0.0, first free port
   from 9000, printed) and takes options through CLI11.
3. F-012 and F-013 have a witness and a disposition each; the throughput
   comparison to the original is a committed script with its output
   (same build type, governor, pinning).
4. Size and checksum options match the owner's rulings on O-021/O-022 and the
   docs/generated config docs agree.
5. Design note A6 accepted or revised by the owner.
