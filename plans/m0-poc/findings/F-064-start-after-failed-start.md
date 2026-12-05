# F-064 — after a `start()` that threw, a second `start()` returns normally and the context is dead

**Kind:** bug (library, lifecycle). **Status:** confirmed (`tools/witnesses/F-064`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-064/run.sh
start() 1: threw
start() 2: returned
send(): stopped; received by the peer within 3 s: 0; failed(): false
```

The witness makes the first pinning of a thread fail once (it defines `pthread_setaffinity_np()`); a thread that cannot be created
takes the same path.

**Cause.** When `context::start()` fails after the receiver thread exists, it calls `request_stop()` (`src/mdp/context.cc:421`),
which sets `stop_flag` and shuts the socket down, joins and rethrows; `started` and `stopped` stay false. The next `start()` passes
the check, creates both threads, which see the stop flag and end, and returns. `mdp/context.h` gives `start()` two outcomes besides
success (`std::logic_error`, `std::system_error`); the dead context reports neither and `failed()` is false.

**What a fix has to keep.** The first exception as it is; afterwards the context either starts for real or `start()` throws.
Which of the two is the owner's to see if the fix makes the failed context unusable ("a stopped context cannot be started again").

**Fix (P4a-S4).** The handler of a failed `start()` marks the context stopped, as the socket is shut down with the threads: the next `start()` throws
`std::logic_error`. A failure before any thread runs leaves the context startable, as before. The choice is in the owner ledger (O-137).
