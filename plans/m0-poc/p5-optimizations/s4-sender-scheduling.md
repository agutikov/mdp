# P5-S4 — Small messages between the blocks of large ones (W-3)

**Goal.** The ruled pull-in of O-037 (R-23): today all blocks of a started message go before any later message
(`src/mdp/sender_window.h`), so a 4 KiB request waits behind a 64-256 MiB transfer. Judged on the Q-013 mixed row.

## Work

1. **Baseline row**: the P4 mixed-size scenario (S4 "small interleaved with large", the 4 KiB request/response
   with a 64/256 MiB transfer on the same pair), 0 and 0.1-1 % loss. If P4 did not take it on the current
   baseline, take it here before any code.
2. **Examples before code**: the sending order for two pending messages (one large, one small) under the old and
   the new rule with the window states, including a loss in a block of the large message.
3. **Change** (sender-local, no wire change): a small message that arrives while a large one is partly sent is
   sent before the remaining blocks of the large one; the blocks of the large one resume. The share of the window
   given to small messages is a named configuration key with a default; the rule never reorders what the peer
   must see in a given order (nothing is ordered between messages, R-18) and never starves the large message
   (a bound, tested).
4. **Invariance**: delivered set and bytes equal; the large message is delivered whole and identical under loss.
5. **Measurement**: latency tail of the small message versus the size of the concurrent transfer; goodput of
   the transfer (must stay inside the noise bound or the cost is stated); the delta is `opt-sched-1`.

## Files in scope

`src/mdp/sender*`, `src/mdp/peer*`, `include/mdp/config.h` (the key), `tests/`, `docs/` (generated key page),
`plans/`.

## Exit criteria

- The small message's tail with a concurrent large transfer no longer scales with the large message's size (or the
  candidate is rejected with the numbers); starvation bound tested; invariance passes.

## Sweeps after the last edit

Full gate; the mixed row and the `iops`/`reqresp` sweeps (must not move); re-profile before S5.
