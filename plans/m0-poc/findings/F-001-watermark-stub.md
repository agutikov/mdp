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

**Witness to build.** Send ids 1..N, drop the confirmation of id 3 only, deliver
the rest; observe watermark and the sender's trimming of confirmation 3.

**Disposition.** Becomes a stage requirement only by owner ruling; P1-S6 is
planned on the assumption that it is wanted (it is the "ACK-of-ACK watermark"
of the ideas).
