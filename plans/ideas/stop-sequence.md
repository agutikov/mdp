# Stop sequence of the library (owner, 2026-12-03)

Kept verbatim, as written by the owner in session (after ruling O-036).
Planned as W-17 in [../protocol-goals.md](../protocol-goals.md), stage
[P2-S5c](../m0-poc/p2-metrics/s5c-stop-sequence.md).

> One small idea - stop sequense for MDP lib: first stop confirming new clients and new message ids, finish reception of already seen, then stop reading network and close socket (kernel starts dropping packets), then wait until user consume all messages, then on timeout drop.
