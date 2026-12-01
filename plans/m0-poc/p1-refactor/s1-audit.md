# P1-S1 — Audit: findings become witnesses

**Goal.** Know what the original really does before changing it. No product
code changes in this stage.

## Work

1. For each of [F-001…F-010](../findings/README.md) write a reproducer against the
   *original* build (`tools/build_original.sh`): a script or a small test
   program under `tools/witnesses/F-NNN/` with expected observable output.
   Examples:
   - F-002/F-003: two original peers on loopback behind a local UDP forwarder
     (`tools/udp_shim.py`, drops with seeded probability) — compare generated,
     received, confirmed counts;
   - F-005: raw datagram with a huge `msg_size_bytes` to an ASan build of the
     original;
   - F-007: send one heartbeat-shaped datagram from a throwaway socket, watch
     the peer table grow and never shrink.
2. Set each row to *confirmed (witness path)* or *refuted (probe path)*;
   wrong answers (F-001, F-005, F-010 if it holds) are filed first, own commit,
   per the repo rule on wrong answers.
3. Record the original's loopback numbers for reference only (not a baseline;
   Q-003): packets/s and bytes/s for 1:1 at default settings, on the machine
   with governor and core placement noted.
4. Absorb `TODO.md` (repo root): each item becomes (a) a stage requirement already
   present in this phase, (b) an entry in `../../roadmap.md`, (c) an owner
   question in the ledger, or (d) dropped with a reason in the commit message.
   Then delete `TODO.md`. (`peer.txt` stays: it is the owner's protocol note.)
5. Absorb in-code `TODO` comments the same way as they are touched by later
   stages; none may remain in product source at S9 without an open-question
   file naming it (and the comment must not cite it: release voice).

## Files in scope

`tools/witnesses/`, `tools/udp_shim.py`, `plans/m0-poc/findings/`, `TODO.md`
(deleted), `plans/roadmap.md`.

## Exit criteria

Every F-row has a status and, when confirmed, a runnable witness whose output is
pasted in the row; the shim itself has an invariance check (drop probability 0
leaves counts unchanged).

## Sweeps after the last edit

Re-run every witness against `mdp-original`; `./run_tests.sh`.
