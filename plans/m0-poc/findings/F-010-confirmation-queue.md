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

**Status: refuted for the two suspicions that were checkable; the remaining text is description.** Output of `tools/witnesses/F-010/run.sh` (also `expected.txt`):

```
duplicate data datagram confirmed again within 150 ms (first-confirmation path): yes
assertion/ASan build survived full-rate traffic and 5000 raw data datagrams: yes
```

(a) A duplicate data datagram is confirmed again immediately (the first-path
queue holds one entry per received packet); only the retransmission copy in
`confirmations` is keyed by id and held once. The finding's "confirmed once"
is wrong. (b) The queue is never empty by construction (the front is popped only
when a second element exists); under `_GLIBCXX_ASSERTIONS` plus AddressSanitizer
4 s of full-rate traffic and 5000 raw data datagrams (several full batches of
1270) abort nothing. Not witnessed: truncation when the shared 1024-message send
array is full (the dropped tail of a portion is registered as sent and repeats
after about 200 ms, so it delays but loses nothing); recorded here only. No
wrong answer. Kind: design limit (confirmations keyed by the peer's id space).
