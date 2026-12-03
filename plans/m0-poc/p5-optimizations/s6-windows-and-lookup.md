# P5-S6 — Slot: windows and lookup structures

**Goal.** Cheaper per-message bookkeeping: the node-based windows and the lookups of the sender and the receiver.

## Possible candidates (provisional)

- S-1 / R-1: the `std::map` and `std::set` nodes per message in the sender and receiver windows replaced by
  flat or ring structures indexed by message id (ids are consecutive per peer); confirmation tracking by
  bitmaps, interval sets or sliding-window bitsets (Judy1 is an optional dependency, only as a measured row).
- Message-id lookup (`std::map`, flat, radix trie, B-tree) and peer lookup R-7 (`std::map<endpoint>`,
  `unordered_map`, flat map): with the key and size distributions of the P4 scalability runs (1-64 peers).
- Queues: `std::list`, `std::deque`, vector-based, ring buffers.

## Work (per candidate)

As in S5. Microbenchmarks use the id sequences and window sizes recorded in P4 (including the reordered and
lossy ones, where a ring has holes); the scalability sweep (peers 1-64) is a must-not-regress row for every
lookup change; the confirmation window's behaviour at the span limit (W-1) is covered by an invariance scenario.
Delta `opt-window-<n>`, `opt-lookup-<n>`.

## Files in scope

`src/mdp/sender_window.*`, `src/mdp/receiver_window.*`, `src/mdp/peer*`, `tools/microbench/lookup`,
`tools/microbench/queue`, `tests/`.

## Exit criteria

Per candidate as in the README; memory per message and per peer reported before and after (it is a claim of the
design, so the bounded-memory verdict and the memory-growth rows are re-taken).

## Sweeps after the last edit

Full gate; heavy suite; the sweeps each brief names; peer scaling and memory rows.
