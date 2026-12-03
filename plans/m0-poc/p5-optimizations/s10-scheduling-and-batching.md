# P5-S10 — Slot: scheduling, sleeps and batching

**Goal.** Latency floors and idle behaviour of the two threads, and batch sizes, without a new execution model (R-7).

## Possible candidates (provisional)

- S-6 / F-008 / `open_questions` `sender-idle-wait`: the sender sleeps 1 ms when a round sent nothing, a floor for
  every confirmation and every first transmission after idle. The P1a measurement says a yield loop lost
  goodput; candidates are a wait that a send or a receive wakes, or an adaptive sleep, judged on the p50/p99 of
  the 4 KiB request/response at low load **and** CPU at idle.
- S-8 the 32-datagram per-peer, per-round bound (O-029) against fairness at many peers; batch sizes of the existing
  `sendmmsg`/`recvmmsg` including the receiver's slot count (`MAX_MSG` of the old `protocol.h`, 1024; since P4a-S5 a configuration key, so
  raising it to 8-64 k, proposed by the owner, R-26(a), O-106, is a configuration sweep, not a code change: memory is about one MTU per slot, 64 k slots is about 96 MiB per context); processing budgets per round.
- Not here: a timeout derived from the round trip (P-2, W-2) and range entries (P-4, W-5) change the protocol:
  ledger rows from S2, not candidates.

## Work (per candidate)

As in S7. The measurement has two targets that pull against each other (latency floor, CPU at idle and at
saturation); both are must-move/must-not-move rows. Delta `opt-sched-<n>` (numbering continues after S4).

## Files in scope

`src/mdp/sender.cc`, `src/mdp/receiver.cc`, `include/mdp/config.h` (keys only with their docs), `tests/`.

## Exit criteria

Per candidate as in the README; idle CPU and request latency at low load reported before and after.

## Sweeps after the last edit

Full gate; heavy suite; latency-throughput and scalability sweeps (fairness at many peers).
