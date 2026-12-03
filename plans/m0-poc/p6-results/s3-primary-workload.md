# P6-S3 — The primary workload and the gaps

**Goal.** The report opens with what the owner decides from: the 4 KiB request/response numbers
([Q-013](../../decisions/Q-013-primary-workload.md)) and, for each gap of
[protocol-goals.md](../../protocol-goals.md), the row that shows it.

## Work

1. Page `01-primary-workload`: requests per second, round-trip p50/p99/p99.9 and CPU per request for the three
   variants (`original` is not comparable here: it has no request/response, Q-003) against `tcp_framed`,
   `udp_mmsg` and, where they have an equivalent, iperf2; the environment state first; the ceiling of the
   machine (`results/env.md`) beside every number.
2. Page `02-three-variants`: original (packets per second only, labelled unreliable), unoptimized, optimized: the
   per-delta table of P5 (alone and cumulative) and the build id and command of each variant.
3. Page `03-gaps`: one row per gap (W-1, W-2, W-3, W-5, W-7, W-11, W-12, W-14): the P4 row that shows it, the
   number, whether P5 changed it, and the owner-decidable target it suggests for a later milestone (a
   suggestion, not a requirement).
4. Every number from a generated table with its re-take command; an anomaly is a finding id with its witness.

## Files in scope

`report/`.

## Exit criteria

- Each row of the three pages is reproduced by one command of `report/retake.md`; a reader can find, for each gap,
  the row that shows it and the sentence that says what it shows.

## Sweeps after the last edit

The generators `--check` and the link check; the re-take of the primary-workload rows once.
