# F-067 — a configured duration beyond about 292 years is accepted and wraps: `delivery_timeout=10000000000s` expires at once

**Kind:** bug (library, an accepted configuration value does the opposite of what it says). **Status:** confirmed (`tools/witnesses/F-067`), filed by P4a-S3, fixed in P4a-S4, regression
([regressions.md](regressions.md)); the expected output of the witness records the fixed behaviour.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-067/run.sh
delivery_timeout=1000000000s: accepted; delivery_timeout event within 2 s: no
delivery_timeout=10000000000s: accepted; delivery_timeout event within 2 s: yes
```

**Cause.** `parse_duration()` (`src/mdp/config.cc:88`) accepts any value whose milliseconds fit 63 bits, and `validated()`
(`src/mdp/context.cc:36`) asks only for a positive one. Time points are nanoseconds: adding the milliseconds to one
(`src/mdp/sender_window.cc:234`, `now + params_.delivery_timeout`) multiplies by a million and overflows above about $9.2 \times
10^{12}$ ms. The witness shows `delivery_timeout`; the other durations are added or converted the same way (read, not shown:
`peer_heartbeat_timeout` in `mdp_peer::evict_if_idle`, `packet_retransmission_timeout`, `reassembly_timeout`). A value of this size
is what a user writes who means "never".

**What a fix has to keep.** Every duration that does not overflow behaves as now. Whether a too large one is refused with a range
text or saturates is a choice about the configuration (no key may change what is delivered).

**Fix (P4a-S4).** `validated()` holds every duration at a hundred years, and `peer_heartbeat_delay` and `packet_retransmission_timeout`, whose waits the
back-off doubles, at a 64th of that: no time point plus a wait overflows. A held key is warned about. The choice between holding and
refusing is in the owner ledger (O-138).
