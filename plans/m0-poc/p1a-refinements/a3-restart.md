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

## Result

- Witness `tools/witnesses/F-012` (current build): owner load gives rate 0 (B
  sends its first window, nothing confirmed, receiver counts `stale_dropped`);
  another port and a run after eviction work; a short B run on A's address is
  reported confirmed and delivered although the receiver delivered none.
- Cause: no incarnation in ids (O-004), not an id-span limit, queue or socket
  state. Disposition: limitation stays (O-024 default); incarnation id (b) is
  the only remedy for the false confirmation and awaits the owner.
- Added: rate-limited warning on stale drops, test in `tests/test_logging.cc`,
  docs in `include/mdp/context.h`, README, `docs/statistics.md`; design with
  worked sequences in `../open_questions/session-restart.md`.
