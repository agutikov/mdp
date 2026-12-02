# F-012 — A second sender started against the same receiver drops to rate 0

**Reported by the owner (P1a input):** start `mdp_peer --listen 127.0.0.1:8882
--dest 127.0.0.1:8881 --rate max --size 1KiB` a second time (after the first
run ended) and the sending rate drops to 0.

**Status:** suspected, not reproduced.

**Hypothesis (to confirm or refute by witness, not assumed).** The receiver
still holds state for the old incarnation of 127.0.0.1:8882 (its watermark
`pccmid`, the pending-confirmation set). The new process restarts ids at 1, so the
receiver classes every datagram as *stale* (id ≤ watermark) and drops it — the
documented "restarted peer is not told apart" limitation (no session ids;
ledger O-004). Alternative causes to rule out: the sender's id-span limit
(`max_enqueued_packets`) with an old peer still unconfirmed; idle eviction not
yet run; receiver delivery queue full; socket buffer state.

**Witness to build.** Receiver stays up; run sender A to completion, then
sender B on the same address; record `duplicates_dropped`/stale counters,
watermarks and delivered count per run; repeat with B on a different port and
after the receiver's `peer_heartbeat_timeout`.

**Disposition.** Needs an owner ruling because the fix candidates (session id
in the header, or incarnation detection by watermark regress) change the
protocol (Q-001, R-7) — see ledger O-024.
