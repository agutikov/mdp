# F-003 — Received messages are not queued for the application

**Where.** `peer_copy_rcvd_data`, `src/mdp/mdp.cc:369-379`: the copy exists, the
`rcvd.push_back` is commented out; the list is cleared at 1,000,000 entries
(dead). The copy is made and discarded on every packet.

**Consequence.** No application delivery exists to verify; "delivered" cannot
be separated from "received" (see TODO.md "received and delivered").
