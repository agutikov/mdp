# F-062 — `send()` can accept a message for a peer that is evicted while it runs: an id is returned, nothing is sent, no event comes

**Kind:** bug (library, a message lost without a word). **Status:** confirmed (`tools/witnesses/F-062`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`; about 1.1 GiB of memory):

```
$ tools/witnesses/F-062/run.sh
send(): ok; 5 s later: no event, the peer gone, message_state unknown
```

The window is the copy of the payload inside `send()`; the witness widens it with the largest message and sweeps the moment of the
send across the eviction check. A smaller message has the same window, narrower.

**Cause.** `queue_one()` (`src/mdp/messaging.cc:69`) looks the peer up (`messaging.cc:85`), copies the payload and calls
`mdp_peer::enqueue()` (`src/mdp/peer.cc:129`), which takes the peer's mutex but does not look at `evicted`. Between the lookup and
the lock the sender thread may find the peer idle (`mdp_peer::evict_if_idle`, which sets `evicted` under that mutex) and erase it
(`src/mdp/sender.cc:520`). The message goes into the queue of a record that is in no table: `send()` answers `ok` with an id, no
thread looks at the queue again, no `timeout` event follows and `message_state()` answers `unknown`. The receiver's path handles the
same race (`handle_data_msg` returns false for an evicted peer and the caller takes the new record).

By reading, the same lookup-then-act gap exists for `connect()` (it pins the record without the mutex, `messaging.cc:172`) and for
`blacklist()` (`messaging.cc:194`): not shown by a witness.

**What a fix has to keep.** `send()` never answers `ok` for a message that can have no outcome; an evicted peer answers
`unknown_peer`, as a `send()` after the eviction does.

**Fix (P4a-S4).** `mdp_peer::enqueue()` answers `evicted` for a record that left the table and `send()` reports `unknown_peer`. `connect()` and `blacklist()`
pin or blacklist a record under its mutex, wait out an eviction under way and take the new record; `evict_if_idle()` reads both marks again
under that mutex. The witness driver, run against the fixed tree, finds no accepted message lost.
