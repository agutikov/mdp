# F-066 — `delivered_repeats=4294967295`, the largest value the key accepts, repeats the delivered confirmation never

**Kind:** bug (library, a configuration value does the opposite of what it says). **Status:** confirmed (`tools/witnesses/F-066`),
open: filed by P4a-S3 (the review), not fixed there.

**Reproduction** (after `ninja -C build`):

```
$ tools/witnesses/F-066/run.sh
delivered_repeats=0: confirmation entries sent again: 0
delivered_repeats=3: confirmation entries sent again: 3
delivered_repeats=4294967294: confirmation entries sent again: more than 3
delivered_repeats=4294967295: confirmation entries sent again: 0
```

**Cause.** `receiver_window::poll()` drops a delivered entry when `r.sends >= params_.max_retries + 1`
(`src/mdp/receiver_window.cc:260`); `max_retries` (here the delivered repeats) is 32 bits, so the sum is 0 for the largest value and
the entry goes after its first send. A lost delivered confirmation then ends at the sender in `delivery_timeout`.

**What a fix has to keep.** The count for every other value; the comparison without the addition that wraps.
