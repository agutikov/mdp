# Open questions (work items, not owner questions)

Cited by nothing in the product. Questions that wait for the owner are in
`../../owner-ledger.md`. One file per topic when a question grows past a line.

| Topic | Raised in | Question | Default / plan |
| --- | --- | --- | --- |
| reliability-design | P1-S6 | Delivered-confirmation reliability: second watermark vs bounded retries; behaviour of abandoned-then-arrived messages. Design note with worked examples is the first commit of the stage. | Defaults in the stage brief |
| id-wrap | P1-S6 | 54-bit id space wrap. | Detect at 2^53, fail loudly; no wrap handling in M0 |
| confirmation-window | P1-S7 | Bitmap window size for very large messages vs confirmation packet size. | Computed in the S7 note |
| rx-queue-policy | P1-S6 | Full delivery queue: drop-unconfirmed (back-pressure by loss) vs stop reading the socket. | Drop-unconfirmed; compare in P4 S5 under overload |
| sender-idle-wait | P1 / P5 | F-008: replace the 1 ms sleep with a wake-up (`sender_send_messages` in `src/mdp/sender.cc`, the one in-code `TODO` left). Speed change, so P5, not P1 (Q-002). | P5 candidate "Scheduling" |
| hardware-offload | P3 | GSO/GRO on/off needs `ethtool -K` (root): scripts written, run by owner. | As stated |
| alloc-counting | P2-S4 | Counting allocations: `mallinfo2` is coarse; counting-allocator hook only in test builds. | Test-build hook |
| clock-source | P2 | `steady_clock` vs `CLOCK_MONOTONIC_RAW`/TSC for latency stamps. | `steady_clock`; revisit if overhead shows in P2-S2 |
| reassembly-release | P1-S7 | A receiver that releases an incomplete message (`reassembly_timeout`) while the sender still sends it cannot complete it: the sender does not resend blocks it counts as confirmed, so the message ends as `timeout` (not delivered, reported as unknown). Documented in `docs/protocol.md`; the library warns at start when the timeout is below 64 retransmission timeouts. A wrong-looking outcome only when the configuration is wrong. | Keep; M1 considers a re-request of confirmed blocks after a release |
| no-flow-control | P1-S6/S7 | No flow or congestion control: a few percent of blocks are sent again at 0 % loss when the retransmission timeout (10 ms in the tests) is short against the round trip under load. Counted (`retransmissions_data`, `blocks_retransmitted`), never wrong, costs bandwidth. | Roadmap M2 (flow control); P4 measures it |
| sender-memory-bytes | P1-S6 | Sender memory is bounded by `max_enqueued_messages` (count), not bytes: 100000 messages of 16 MiB are accepted in principle. A risk for an application that does not size the limits; the library does not allocate beyond what `send()` accepted. | Application sizes it; byte limit is an M2 item |
| reserved-config-keys | P1-S5 | `peer_start_heartbeat_timeout` and `max_confirmation_delay` are accepted and stored, not used (`docs/config-keys.md`, state `reserved`). | Implement or drop in P1a/M1; the generated page says so meanwhile |
| delivered-best-effort | P1-S6 | `delivered_by_peer` is best effort: the delivered entry is repeated `delivered_repeats` times and then forgotten; `delivery_timeout` is reported instead, never a wrong state (reliability-design). | Keep for M0 Closes when [Q-014](../../decisions/Q-014-delivered-is-received.md) is built in P5: the delivered confirmation is removed. |
| session-restart | P1-S6 | A restarted peer reusing ids is not told apart (F-012, ledger O-004, O-024). | Closed in P1a-A3b: incarnation in every confirmation (Q-008); options and the ruling in [session-restart.md](session-restart.md) |
| one-way-same-host | P1-S8 | `mdp_peer` one-way times use one steady clock and are valid on one host only (ledger O-006). | As stated |
| checksum | P1a-A5 | What the checksum protects, coverage, algorithm, cost. | [checksum.md](checksum.md); default applied as Q-009, pending owner review (O-022) |
| libraries | P1a-A0 | Which libraries are adopted, which Boost headers earn a place, which libraries later phases may pull in. | [libraries.md](libraries.md); nothing beyond A0 adopted without the owner |
| throughput-gap | P1a-A2 | F-013: the gap to the original under controlled conditions, decomposed and profiled. | [throughput-gap.md](throughput-gap.md); explained, one parity fix |
| performance-issues | P1a-A2 | Every place found where the build spends more than it must, with a proposal each. | [performance-issues.md](performance-issues.md); P5 / M2 / M3 (O-032 ruled: P5, superseded for R-2 by Q-014; O-033, O-034 built) |
| buffer-layout | P1a-A6 | Header and payload iovecs, application headers, receiving without a reassembly copy; alignment probes. | [buffer-layout.md](buffer-layout.md); agreed by the owner, [Q-010](../../decisions/Q-010-buffer-layout.md) |
| stop-sequence-design | P2-S5c | The stop sequence (W-17): closing, network closed, application drains; the closing notice; two budgets. | [stop-sequence-design.md](stop-sequence-design.md); defaults O-054..O-056 |
