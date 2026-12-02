# P1-S9 — Close the phase

**Goal.** Review-ready report and a clean hand-over; nothing new is built.

## Work

1. Report `plans/m0-poc/p1-refactor/report.md`: what exists now; the wire
   changes made (list from Q-001); examples with real output — a 1:1 run at 0 %
   and 10 % loss with verification, the same run via the original build for
   contrast, a fragmented message, the stats CSV head; each with the command that
   produced it and its output pasted; findings table with final dispositions.
2. `README.md` and `docs/` rewritten to the current state (protocol page:
   wire format, state machines, API, config keys — numbered `NN-name` pages,
   diagrams as source + rendered file stamped with the source hash, not ASCII
   art). Claims in them carry the test or command that pins them; generator
   `--check` in the gate for anything derived (config keys, stats schema).
3. Re-aim references; (`TODO.md` already gone, S1); no product line cites the plans
   (release-voice passes).
4. Open items: the phase's unresolved questions move to `../README.md`'s list of
   open items and the owner ledger; closed ones stay with this folder (kept
   until M0 ends).
5. Update `plans/STATUS.md`.

## Exit criteria

Owner-readable report; `./run_tests.sh` green on the last commit; nothing in
the report is a bare number without the command that retakes it.

## Sweeps after the last edit

Full gate once on the final commit (one gate per batch, on its last commit);
link check over `docs/`, `README.md`, `plans/`.
