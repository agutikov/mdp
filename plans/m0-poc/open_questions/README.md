# Open questions (work items, not owner questions)

Cited by nothing in the product. Questions that wait for the owner are in
`../../owner-ledger.md`. One file per topic when a question grows past a line.

| Topic | Raised in | Question | Default / plan |
| --- | --- | --- | --- |
| reliability-design | P1-S6 | Delivered-confirmation reliability: second watermark vs bounded retries; behaviour of abandoned-then-arrived messages. Design note with worked examples is the first commit of the stage. | Defaults in the stage brief |
| id-wrap | P1-S6 | 54-bit id space wrap. | Detect at 2^53, fail loudly; no wrap handling in M0 |
| confirmation-window | P1-S7 | Bitmap window size for very large messages vs confirmation packet size. | Computed in the S7 note |
| rx-queue-policy | P1-S6 | Full delivery queue: drop-unconfirmed (back-pressure by loss) vs stop reading the socket. | Drop-unconfirmed; compare in P4 S5 under overload |
| sender-idle-wait | P1 / P5 | F-008: replace the 1 ms sleep with a wake-up. Speed change, so P5, not P1 (Q-002). | P5 candidate "Scheduling" |
| hardware-offload | P3 | GSO/GRO on/off needs `ethtool -K` (root): scripts written, run by owner. | As stated |
| alloc-counting | P2-S4 | Counting allocations: `mallinfo2` is coarse; counting-allocator hook only in test builds. | Test-build hook |
| clock-source | P2 | `steady_clock` vs `CLOCK_MONOTONIC_RAW`/TSC for latency stamps. | `steady_clock`; revisit if overhead shows in P2-S2 |
