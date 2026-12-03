# P5-S6 — Workload decomposition: implementation

**Goal.** Build what the decision of [S5](s5-decomposition-design.md) chose, behind configuration whose default is
the current layout, and keep it only if the measurements support it (R-5).

## Work

1. **Per chosen option, one delta** `opt-thread-<n>`, in the order the decision names. Start from the smallest
   (typically A: a receive thread and a handler): queue first (SPSC ring of datagram batches with ownership of the
   receive slots passing through it), with its own tests and a microbenchmark, then the roles on top.
2. **Behaviour invariant**: worker count 1 is the current layout and is checked identical (same delivered sets,
   bytes and verdicts, same statistics totals); counts above 1 give the same delivered set on every invariance
   scenario (loss, reordering, duplication, restart, stop, large messages, many peers). The stop sequence keeps its promise with data
   in flight between threads: the quiescence check covers the queues, with a test that stops while they hold data.
3. **Sanitizers before numbers**: TSan and ASan at worker counts 1, 2 and 4 on the whole suite; F-023 is known and
   open (O-098): a new failure is told apart from it by its witness before it is filed.
4. **Measurement at equal CPU budgets**: the unoptimized-peer build and the delta at the same number of CPUs
   (the budget that holds the baseline's own threads and the delta's extra ones), swept over the budget, so the
   curve answers "what do N CPUs buy" and the cost of a wake-up shows; A/B interleaved; sweeps: the primary
   workload (throughput and the round-trip tail: the handoff must not cost the tail more than the bound unless the throughput
   gain is stated against it), `iops`, `bulk`, many peers (fairness and the per-peer lock), and idle CPU. Each
   thread's CPU is reported (`per_thread` collectors), not only the total.
5. **Keep or revert** by the README rule; rejected options get their `evaluation/` file with the numbers.
   Worker counts that do not help are not shipped as defaults: the default stays 1 unless the numbers say otherwise
   and the owner agrees (a changed default is a ledger row).
6. Docs (`api.md`, `config-keys.md` generated, `statistics.md`) describe the keys and the thread layout in the
   current state; the architecture diagrams of `docs/architecture/` are redrawn for the options that stay, and the
   generator `--check` fails if they are not.

## Files in scope

`src/mdp/` (receiver, sender, context, queue), `include/mdp/config.h` (keys), `src/peer/` (flags if needed),
`tests/`, `docs/`, `tools/microbench/`.

## Exit criteria

- Per kept delta: the tests above, the equal-CPU curves against the baseline with spread, the keep paragraph; per
  rejected option: the negative-result file; the thread diagrams in `docs/` match the code.

## Sweeps after the last edit

Full gate (ASan, UBSan, TSan), heavy suite, mutation build; the sweeps above; re-profile (P4-S8 commands)
before S7.
