# P5-S9 — Slot: synchronization, counters and clocks

**Goal.** Fewer locks, atomics and clock reads per datagram, with the same threads (Q-001).

## Possible candidates (provisional)

- R-6 the per-peer mutex that serializes all per-message work of a peer (smaller scope, split by direction);
  R-5 the `rx_mutex` and event notification per message (notify only on empty-to-non-empty); R-9 the reassembly
  budget by compare-and-swap; S-7 a versioned snapshot of the peer table instead of a copy per round.
- S-2 refcount traffic of the payload `shared_ptr` per transmission; S-5 about ten atomic read-modify-writes per
  datagram for counters (per-thread counters merged at read, which changes nothing observable); S-10 and R-8
  clock reads once per batch.

## Work (per candidate)

As in S7. Each change is a sanitizer matter first: ThreadSanitizer and the stop-sequence, restart and loss tests
run before any number is taken; F-023 is known and open (O-098): a new TSan failure is told apart from it by its
witness (`tools/witnesses/F-023/run.sh`) before it is filed. Counter changes must keep the statistics schema and
the verdicts' arithmetic (the verdict checks read the counters). Delta `opt-sync-<n>`.

## Files in scope

`src/mdp/` (context, peer, sender, receiver, stat counters), `tests/`.

## Exit criteria

Per candidate as in the README; no new TSan finding; counters read identical totals on the invariance scenarios.

## Sweeps after the last edit

Full gate (the TSan step is the one that matters); heavy suite; the sweeps each brief names, with 1 and many peers.
