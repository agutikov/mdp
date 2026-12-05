# F-061 — `config::on_error` is called while the receiver holds a peer's mutex: a callback that asks its context for anything of that peer never returns

**Kind:** bug (library, deadlock). **Status:** confirmed (`tools/witnesses/F-061`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-061/run.sh
on_error: entered (confirmations_overflow)
on_error: stats_snapshot() inside it did not return within 5 s
```

**Cause.** `message_accepted()` (`src/mdp/receiver.cc:52`) runs under the peer's mutex (its callers lock it at `receiver.cc:113` and
`receiver.cc:172`) and calls `context::impl::fail()` for `confirmations_overflow` (`receiver.cc:66`), which calls `cfg.on_error`
on the same thread (`src/mdp/context.cc:369`). `stats_snapshot()`, and anything else that locks that peer, then locks a mutex its
own thread holds. The receiver thread never leaves: the peer stays locked, the sender thread blocks on it and `stop()` cannot join.
`mdp/context.h` says the opposite ("Threads": the library never calls back into the application from a thread that holds one of
these mutexes; "Errors": the callback is how a failure is told). The other two callers of `fail()` (`receive_failed`,
`send_failed`) and the sender's `id_space_exhausted` hold no mutex.

**What a fix has to keep.** The failure and its text as they are, the first error still the one recorded; the call moved to after
the peer's lock is released.

**Fix (P4a-S4).** `message_accepted()` returns the failure instead of raising it; the two callers call `context::impl::fail()` after releasing the peer's mutex.
The error, its text and which error is recorded first are unchanged.
