# Restarted peer on the same address (F-012, ledger O-004, O-024)

Cause (witness `tools/witnesses/F-012`): ids carry no incarnation. The receiver
keeps, per address, a watermark W (everything at or below it was handled and
may be forgotten) and a set of ids it confirmed above W. A new run of the
sender on the same address starts at id 1.

## What happened before the fix

Receiver R has A's run: ids 1..N handled, W = N (or W lags, with entries above).
B (same address) sends 1, 2, 3.

| Step | Datagram | R's action | B sees |
| --- | --- | --- | --- |
| 1 | B -> R data id 1 | 1 <= W: stale, dropped, no confirmation, `stale_dropped`++ | nothing |
| 2 | R -> B confirmation, entries `received(1..N)` still repeated for A's run | | entry for id 1 matches B's pending id 1: confirmed (never delivered) |
| 3 | B -> R retransmits ids not confirmed | stale again | window fills, rate 0 if no entries cover it |

Two outcomes: rate 0 (nothing confirms B's window; B retransmits then times
out) and a false confirmation (step 2). After `peer_heartbeat_timeout` of
silence and once R holds nothing for the old run, R evicts the peer and B is a
new peer (id 1 fresh): works. A different port is a different peer: works.

## Built (P1a-A3b, ruling O-024, [Q-008](../../decisions/Q-008-incarnation.md))

Option (b) in the owner's shape: an incarnation word (start time and pid) in every
confirmation. The same sequence with the fix, R holding A's run (incarnation 3) and
B (same address, incarnation 7) starting:

| Step | Datagram | R's action | B sees |
| --- | --- | --- | --- |
| 1 | B -> R hello: confirmation, watermark 0, incarnation 7, answers nothing | 7 > 3: new run; A's state dropped, A's pending messages to B end `peer_restarted`, `peers_restarted`++, warning; R answers at once: incarnation 3, answers 7 | |
| 2 | R -> B | | the answer names B's run: B may send data now (before it, B's messages wait in its queue) |
| 3 | B -> R data id 1 | fresh: delivered, confirmed | confirmation entry for id 1, answering run 7: believed |
| 4 | R -> B an old entry repeated for A's ids (sent before step 1 was processed), answering run 3 | | not believed (`stale_incarnation` counts a named other run) |
| 5 | a late datagram with incarnation 3 | dropped whole, `stale_incarnation` | |

Data waiting for the answer is what closes the reordering hole: a data datagram has
no incarnation, so one that overtook the hello with an id above the old watermark would
have been delivered into A's state and again after the restart. Not built: a data
incarnation (option (c), heuristics, stays rejected); a clock that stepped back is
detected (smaller incarnation), warned and gives today's behaviour for that run.
Open item: none.
