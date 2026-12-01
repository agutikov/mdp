# F-010 — Confirmation bookkeeping quirks

**Where.** `push_confirmation`/`get_first_confirmations_portion`
(`mdp.cc:135-161`): the queue is assumed never empty (`back()` on an empty
queue is undefined; the constructor seeds one vector and the getter re-seeds it);
a full batch is returned only when `front()` is non-empty. The heartbeat is sent
only when no confirmations were prepared in the same iteration and is rate
limited by `last_heartbeat_sent`, which is also updated by confirmation sends.
`confirmations` is keyed by id from the *peer's* id space and shared by all
messages of that peer.

**To check.** Behaviour at empty/full boundaries and under id duplicates
(`emplace` ignores a duplicate id, so a duplicate data packet is confirmed once).
