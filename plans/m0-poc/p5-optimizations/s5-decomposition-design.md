# P5-S5 — Workload decomposition: design

**Goal.** Decide, from the profiles and by arithmetic before any code, whether and how the work of a context is
split between threads. Owner's questions (R-26(b)): run the receiver in several threads, one fetching datagrams
with `recvmmsg` and another handling them; whether to split the sender and receiver threads by kind of work; and
whether several workers doing the same work (several senders, several receivers, several instances of parts) help.
The scope boundary is [O-104](../../owner-ledger.md): splits within a context and a number of workers per
role are in; thread-per-core, per-core sockets with a shard of peers and NUMA placement (M5, H7) are proposals.

## Work

1. **The facts first** (P4a-S1 diagrams of the current state, P4-S8 profiles): per thread, the share of time in
   system calls, in parsing and bookkeeping, waiting on locks, idle; which thread is the bottleneck at each of
   the sweeps (primary workload, `iops`, `bulk`, many peers); what the kernel side costs (softirq on loopback runs
   in the sender's context, K-3). A split helps a role only if that role's thread is the saturated one.
2. **Options** drawn as `dot` files (Q-015) in `decomposition/` next to the first sketches of P4a-S1, each with the
   threads, the queues between them, what each thread owns, and the locks it needs:
   - A. receive thread (drains the socket with `recvmmsg` into a ring of datagram batches) plus one handler thread;
   - B. A with N handlers, datagrams of one peer always to the same handler (a hash of the peer) so per-peer order and
     the per-peer lock stay uncontended;
   - C. the sender cut in two: a scheduler (windows, deadlines, retransmission choice) and a transmitter that only
     builds and sends batches;
   - D. a timer thread of its own (heartbeats, retransmission deadlines, expiry);
   - E. several receive threads on one port (`SO_REUSEPORT`, the kernel hashes the four-tuple) and several senders sharded by
     peer; F. several instances (contexts) per process on different ports (already possible; measured, not built).
3. **Worked examples before code** (CLAUDE.md "design before building"): a batch of 32 datagrams through option A
   and B with the queue states, a confirmation that must go out while the handler is busy, a restart (Q-008) and
   the stop sequence (P2-S5c: the closing notice must still see what is queued between the threads: where
   `quiescent()` looks, F-023), loss and reordering (nothing is ordered between messages; the datagrams of one peer
   keep their order inside a handler).
4. **Cost model with numbers from the profiles**: what a handoff costs (queue push and pop, cache-line traffic, a
   wake-up when the queue was empty, buffer ownership transfer), the latency a handoff adds to the 4 KiB round trip,
   the CPU budget (the runner pins a budget of CPUs, R-4 "identical CPU budgets": two threads where there was one need
   two CPUs, so the comparison is at **equal CPUs**, with the baseline given the same CPUs for its own threads and
   for more instances where that is the fair rival), and an upper bound by Amdahl from the shares of step 1.
5. **Probes that only measure** (`tools/microbench/`): a receive-only loop (`recvmmsg` into slots, drop) at the
   rate the sender can offer, to show how much of the receiver's thread is the drain and how much is handling; an
   SPSC ring between two threads at the batch sizes in play; neither changes the library.
6. **Interfaces**: configuration keys (`receive_workers`, `send_workers` or the chosen names) whose default 1
   keeps today's layout bit for bit (speed, never the answer); no public API change; the statistics keep their
   meaning and gain per-thread queue depth and handoff counters if the design needs them (schema version rises).
7. **Verification plan**: the oracle and invariance scenarios at worker counts 1, 2, 4 and under packet
   filter loss, reordering, duplication, restart and stop; TSan and ASan on every worker count; no timing in a gate test;
   verdicts unchanged.
8. **Decision record** `plans/decisions/Q-0NN-thread-layout.md`: the chosen option(s), the rejected ones and
   why, with the numbers; options that need the M5 form go to the ledger and the roadmap. If no option is
   supported by the arithmetic the stage ends with that result (a negative result is a result, R-10) and S6 is dropped.

## Files in scope

`plans/m0-poc/p5-optimizations/decomposition/`, `tools/microbench/`, `plans/decisions/`, `plans/owner-ledger.md`.
No library change.

## Exit criteria

- Diagrams of now and of each option; the cost model with its inputs; the probes' numbers with commands; the
  decision record with the verification plan; ledger rows for what waits.

## Sweeps after the last edit

None for the library; the probes re-taken after their last edit; release voice and generators `--check`.
