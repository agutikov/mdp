# P5-S2 — Candidate list from the P4 profiles

**Goal.** The order of work is read from the P4 evidence, not chosen. Plans only; no code.

## Work

1. Read the ranked bottleneck list of P4-S8 (`plans/m0-poc/p4-baseline/bottlenecks.md`). Map every entry that is classified
   "implementation" to the cost ids of [performance-issues.md](../open_questions/performance-issues.md) (S-, R-,
   P-, A-) and the candidate areas of the README; an entry that maps to none is a new candidate with its own
   evidence. "Protocol-inherent" and "configuration" entries are not candidates: they go to the roadmap or to
   the report as findings.
2. One brief per candidate from [candidate-template.md](candidate-template.md): hypothesis and expected effect
   with its arithmetic (recoverable share from the profile), files in scope, the sweeps that must move, the
   sweeps that must not, invariance scenarios, the microbenchmark alternatives, the revert condition.
3. Assign candidates to the stage slots S7-S11 (a slot with no supported candidate is dropped with a one-line
   note; a candidate no slot fits gets a new slot). S3 (confirmations) and S4 (sender scheduling) are fixed by
   rulings and keep their place. The order inside S7-S11 is by recoverable share, largest first.
4. Candidates that need a wire or API change (W-5 range entries, P-4, a timeout from the round trip, P-2) or a
   new dependency (Judy, an allocator linked in) are **not** assigned: each becomes an owner-ledger row with the
   evidence, and waits for its ruling (R-22 allows cheaper machinery, not a protocol change by default).
5. Out of scope by R-7 (io_uring, AF_XDP, GSO/GRO as a redesign, full zero-copy, multithreading redesign) stay
   in the report's follow-up section; a probe that only measures is allowed.

## Files in scope

`plans/m0-poc/p5-optimizations/` (briefs per candidate under `candidates/`), `plans/owner-ledger.md`.

## Exit criteria

- Every candidate brief has hypothesis, arithmetic, must-move and must-not-move sweeps, revert condition; each
  traces to a profile entry or to a ruling.
- The ordered slot list is in the README table; the ledger holds the candidates that wait for a ruling.

## Sweeps after the last edit

None (plans only); release voice and generators `--check`.
