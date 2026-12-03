# Plans

Plan tree: **milestone → phase → stage**. A finished plan is deleted (it stays
in `git log --diff-filter=D`) after references are re-aimed; only unfinished
work lives here. Status is in [STATUS.md](STATUS.md).

```
plans/
  STATUS.md            where we are
  owner-ledger.md      questions that wait for the owner (O-NNN, sticky)
  rulings.md           the owner's rulings, in their words (binding)
  roadmap.md           later milestones M1..M6, briefly
  protocol-goals.md    the owner's protocol goals against the code; planned work items (W-n, sticky)
  decisions/           one file per decision, final answer only (Q-NNN, sticky)
  ideas/               the owner's own writing, kept verbatim
  m0-poc/              milestone 0: preliminary proof of concept (detailed)
    README.md          goal, scope, exit criteria, phase list
    findings/          audit results, one file per topic (F-NNN)
    open_questions/    work items (not owner questions)
    p1-refactor/ … p6-results/   phases (p4a-code-review sits between P4 and P5); README + one file per stage
```

## Conventions

- A phase has a README (goal, scope, exit criteria) and one file per stage
  (`sN-name.md`). A stage that needs its own folders becomes a folder with a
  README. `findings/`, `open_questions/`, `evaluation/` exist where there is
  something to put in them.
- A stage brief: goal, files in scope, exit criteria, and which sweeps run
  **after the last data/corpus edit**.
- At a phase's close: open items move up to the milestone, closed ones go with
  the phase. At the milestone's close: open items go to the next milestone.
  Declared for M0: phase folders are kept until M0 ends (the final report
  cites them).
- Ids are never reused. Decisions are cited bare (`Q-001`). Open questions are
  cited by nothing in the product.
- Product text (README, headers, source comments, tests) never cites anything
  in this tree. The release-voice check (P1-S0) enforces it.
- `ideas/` is authoritative on intent. `../peer.txt` is an older owner
  note still in place. The former `TODO.md` was absorbed by P1-S1 (items mapped
  in `roadmap.md`, the owner ledger and the P1 stage briefs; the file is in git
  history).
