# F-015 — `tx_delivered_confirmed` of `mdp_peer` counts every delivered confirmation, not only load messages

**Where.** `src/peer/runner.cc`, `runner::on_event`: every `delivered_by_peer`
event increments `tx_delivered_`, including the one for the end-of-stream
marker (and, in `reqresp`, for the responses a responder sends). The field is
documented as "Load messages the peer confirmed as delivered", and its sibling
`tx_confirmed` does count load messages only (`handle_terminal`), so a clean run
reports `tx_delivered_confirmed > tx_messages`. The record of a message is gone
when its received confirmation arrives, which is before its delivered one, so
the event cannot be classified without keeping the kind.

**Witness.** `tools/witnesses/F-015/run.sh` (current build): 100 messages of 64
bytes, clean run; output (also `expected.txt`):

```
run clean: yes
tx_confirmed equals tx_messages: yes
tx_delivered_confirmed above tx_messages: yes
```

stderr of the same run: `tx_messages 100 tx_confirmed 100 tx_delivered_confirmed 101`.

**Status: confirmed (wrong answer in a reported field; the library counter
`messages_confirmed_delivered`, which counts every message, is right).** Found
while defining the delivered-by-peer metric in P2-S1. Not fixed there. The
delivered confirmation leaves the protocol when [Q-014](../../decisions/Q-014-delivered-is-received.md)
is built (P5), and the field with it, so the fix is to remove it then; the
metric catalogue defines the metric on the library counter meanwhile. Kind: bug.
