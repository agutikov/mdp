# F-001 — Watermark is the maximum confirmed id

**Where.** `peer_consume_confirmations`, `src/mdp/mdp.cc:394-413` (the code
comment calls it a stub).

**Suspicion.** `complete_confirmed_msg_id` becomes the largest confirmed id. The
peer trims its stored confirmations up to it (`trim_confirmations`) and, once
duplicate detection exists, treats ids at or below it as already seen. With
loss or reordering of confirmations an unconfirmed lower id is then abandoned.
Correct value: (smallest id still awaiting confirmation) − 1, or the last sent
id when nothing is pending. Today it only looks right because no data message
is ever pending (F-002).

**Witness.** `tools/witnesses/F-001/run.sh` (sender, shim, receiver on loopback;
the shim strips the confirmation entry of id 3 from every packet and nothing
else; the trace shows the watermark word of every service packet the sender
emits).

**Disposition.** Becomes a stage requirement only by owner ruling; P1-S6 is
planned on the assumption that it is wanted (it is the "ACK-of-ACK watermark"
of the ideas).

**Status: confirmed (wrong answer).** Output of `tools/witnesses/F-001/run.sh`
(also `expected.txt`; run-to-run numbers go to stderr):

```
data id 3 reached the receiver: yes
receiver sent a confirmation entry for id 3: yes
confirmation entries of id 3 that reached the sender: 0
sender announced watermark >= 3 (correct value: 2): yes
receiver stopped repeating id 3 (last entry before the final quarter of its confirmation packets): yes
```

Id 3 stays unconfirmed at the sender, yet the sender announces a watermark above
it as soon as any higher id is confirmed; the receiver then trims and stops
repeating its confirmation of 3. With data retransmission (F-002) such an id
would be abandoned, not resent. Kind: bug.

**Disposition: fixed in P1-S6.** The watermark is (smallest id awaiting a received-confirmation) - 1, or the last sent id when none pending, and never decreases (`sender_window::watermark`). Moved to [regressions.md](regressions.md).
