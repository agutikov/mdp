# P6-S9 — Review and close M0

**Goal.** The owner reads the report and accepts or revises it; the milestone closes.

## Work

1. The report is handed over with a reading order and the list of defaults the owner may want to review (ledger).
   Nothing in this stage starts without the owner's word: the owner's revisions go back to the stage that owns the page.
2. M0 exit criteria checked one by one with evidence (gate, three variants, one command per number, Q-003 for
   goodput, the TCP vs MDP report, findings register disposition, roadmap).
3. After acceptance and only then: the phase folders of M0 are deleted once every reference is re-aimed (grep the
   repository for each old path; the report's check already forbids them), `plans/README.md` conventions updated,
   `STATUS.md` rewritten for the next milestone, open items to the roadmap (done in S7). The milestone's own
   README, `rulings.md`, `decisions/`, `findings/` and the ledger stay.

## Files in scope

`plans/`, `report/`.

## Exit criteria

- Owner accepts or revises; M0 exit criteria met; the tree has no dangling reference; STATUS and the roadmap say what is next.

## Sweeps after the last edit

Full gate; the report checks; a grep for deleted paths.
