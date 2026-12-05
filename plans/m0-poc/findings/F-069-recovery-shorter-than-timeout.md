# F-069 — A recovery episode can be recorded shorter than the retransmission timeout it began with

**Kind:** bug (library, statistics: `recovery.recovery_time`). **Status:** confirmed (`tools/witnesses/F-069`), found by the gate of
P4a-S4, open: older than the refactor, not fixed ([O-139](../../owner-ledger.md)).

**Reproduction** (after `ninja -C build`; whether the two threads meet so is the scheduler's, the driver looks for up to 20 s):

```
$ tools/witnesses/F-069/run.sh
a recovery episode shorter than the retransmission timeout it began with: recorded
```

Five of six runs on this tree recorded one, and three of three against the library built from the commit the refactor started on
(`dde36e5`).

**What the gate showed.** `metrics_runs` of the TSan build, scenario `reqresp_4k`, check `recovery_time_bounds`:
`receiver: recovery times (sum 18870864 ns, median 18870864 ns) below 1 episodes of one timeout 20000000 ns`.

**Cause.** `handle_confirm_msg()` (`src/mdp/receiver.cc:352`) reads the clock before it takes the peer's mutex, and hands that
reading to `mdp_peer::on_entries()` (`:394`). The sender thread may take the mutex in between with a later reading that is past the
deadline, and send the message again. The episode begins at the previous transmission and ends at the receiver's reading, which is
earlier than the retransmission: it is shorter than one timeout. `docs/metrics/06-recovery.md` says an episode is at least one
retransmission timeout, and the check holds the runs to it.

**Effect.** One histogram sample of an episode that the sender's own retransmission made up: the message was confirmed in time.
Nothing delivered or reported about a message changes.

**What a fix has to decide.** Whether the confirmation is stamped under the mutex (which moves the end of every timed interval that
a confirmation closes), the window ends such an episode no earlier than its retransmission, or the definition and the check say
that an episode can be shorter when the confirmation was already read.
