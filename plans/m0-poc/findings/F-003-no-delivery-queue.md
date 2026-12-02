# F-003 — Received messages are not queued for the application

**Where.** `peer_copy_rcvd_data`, `src/mdp/mdp.cc:369-379`: the copy exists, the
`rcvd.push_back` is commented out; the list is cleared at 1,000,000 entries
(dead). The copy is made and discarded on every packet.

**Consequence.** No application delivery exists to verify; "delivered" cannot
be separated from "received" (see the former `TODO.md`, "received and delivered message state", now P1-S6 and O-003).

**Status: confirmed.** Output of `tools/witnesses/F-003/run.sh` (also `expected.txt`):

```
receiver took in at least 100000 data packets: yes
receiver memory growth below a quarter of the payload received: yes
uncommented source lines that append to the per-peer received list: none
commented-out append: 374: // peer->rcvd.push_back(std::move(v));
public functions of the original header: mdp_print_state, mdp_start_receiver, mdp_start_sender
```

One observed run: 1.65 M data packets (1616 MiB of payload) received, the
receiver's resident memory grew from 5.6 to 11.9 MiB. The only append to the
per-peer list is commented out (`mdp.cc:374`) and the public header offers no
call that returns a received message. "Delivered" cannot be told from
"received". Kind: unfinished feature.

**Disposition: done in P1-S6.** Received messages go to a bounded delivery queue (`max_rx_queue`) read by `receive()`; duplicates are dropped; the delivered confirmation is sent when the application takes the message.
