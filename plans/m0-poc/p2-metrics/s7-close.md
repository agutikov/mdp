# P2-S7 — Close the phase

**Goal.** Owner-readable report with a worked example per metric category from a real run, and the blind spots listed.

## Work

1. `report.md`: for each category one real run, command, and the pasted values; every ideas-table metric present or "unavailable (reason)".
2. Blind spots and measurement hazards found (e.g. loopback is not a network, powersave governor, SMT siblings, clock resolution of per-thread CPU).
3. Open items to the milestone; STATUS; ledger additions (defaults taken).
4. Gate once on the final commit; heavy suite once.

## Files in scope

`plans/m0-poc/p2-metrics/`, `docs/metrics/`.

## Exit criteria

- All S1–S6 exit criteria met with evidence pointers in the phase README.
- No bare numbers in the report without the retaking command.

## Sweeps after the last edit

Full gate on the last commit (one gate per batch); link check.
