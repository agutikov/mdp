# P1a-A3 — Second sender run drops to rate 0 (F-012)

**Goal.** Find out whether it is the documented no-session-id limitation or
something else, and propose the fix without changing the protocol unasked.

## Work

1. Witness under `tools/witnesses/F-012/` per the finding (receiver up, sender A
   to completion, sender B on the same address; B on another port; B after
   `peer_heartbeat_timeout`).
2. Observe counters (stale/duplicate drops, watermarks, queue gauges) and name
   the cause.
3. Options, each with a worked packet sequence (design before building): (a) idle
   eviction makes it work after the timeout — already so, just document the wait
   and make it visible in logs/counters; (b) sender-side incarnation id in the
   header (protocol change → needs the owner: O-024); (c) receiver-side detection
   when ids restart below the watermark with no pending state (heuristic; where
   it cannot be sure it must detect, warn loudly, claim nothing).
4. Apply only what the owner's ruling allows; with the default (limitation
   stays) the stage ends with the witness, counters/log line that make the cause
   obvious ("dropped N stale datagrams from X: peer restarted?") and docs.

## Exit criteria

Witness green/red as designed; F-012 disposition; if a fix is applied: regression
test in the corpus, wire change listed.
