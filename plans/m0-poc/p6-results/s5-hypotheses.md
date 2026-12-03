# P6-S5 — Hypotheses

**Goal.** For each hypothesis the PoC could test, what the data says: supported, not supported, not tested.

## Work

Page `07-hypotheses` (source: `ideas/ideas.md` section 6; R-10: each is tested separately and a negative result is a
result): H1 (message-oriented against stream, only on the classes tested), H4 (no head-of-line blocking between
messages: tail latency under loss, the mixed row), H5 (batch-oriented engine lowers cycles per message: the
`sendmmsg`/`recvmmsg` baselines against the unbatched, CPU per message), and partly H3 (reception separated from
delivery: what Q-014 changed and its measured cost) and H8 (a tuned kernel path against kernel bypass: only the
ceilings of the machine can be said, the bypass side is not tested). H7 (shared-nothing scaling) only as far as the thread decomposition of P5-S5/S6 measured it within one context (the shared-nothing form itself is not built). Every other hypothesis is listed "not tested
in M0" with the milestone the roadmap gives it. Each verdict cites the rows, the confidence (spread against
the bound, the environment state) and the conditions under which it would flip.

## Files in scope

`report/`.

## Exit criteria

- Every hypothesis H1-H10 has a verdict line; each "supported" or "not supported" has a table and a command; a
  verdict made on orientation-only numbers says so in its line.

## Sweeps after the last edit

Generators `--check`; link check.
