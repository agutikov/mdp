# P5-S5 — Slot: memory and copies

**Goal.** Fewer allocations and copies per message, inside the current buffer model (no zero-copy redesign, R-7).
A slot: the candidates in it are those that P4-S8 ranks; the list below is what the cost register offered before the
profiles existed, to be confirmed or dropped by [S2](s2-candidates.md).

## Possible candidates (provisional)

- S-3 two iovecs per datagram `[header slot][view into the payload]` instead of copying the block into the send
  slot (Q-010 item 2); R-3 block pool and lists for the receive side; R-4 and S-4 a pooled size-class allocation for
  payloads, optionally `send(buffer&&)` (an API addition: its own ruling); S-9 scratch vectors in the confirmation
  builder; `std::pmr`, object pools, buffer reuse, preallocation.
- Allocators by `LD_PRELOAD` first (glibc, jemalloc, tcmalloc, mimalloc): a measurement row, not a code change;
  linking one in is a new dependency and waits for the owner.

## Work (per candidate)

Brief from [candidate-template.md](candidate-template.md) in S2; microbenchmark of the alternatives; implement behind
the existing interface; invariance (large messages, loss, restart, bounded memory); A/B sweeps; keep or revert by
the README rule; delta `opt-mem-<n>`; re-profile after each kept delta before the next candidate.

## Files in scope

`src/mdp/` (buffers, sender, receiver, messaging), `tools/microbench/alloc`, `tools/microbench/copy`, `tests/`.

## Exit criteria

Per candidate as in the README; the stage lists kept and rejected ones with numbers; `bounded_memory` and the
allocation-count collector show the allocations per message before and after.

## Sweeps after the last edit

Full gate; the sweeps each brief names; the allocation counts (`-Dcount_allocs=true` build) re-taken.
