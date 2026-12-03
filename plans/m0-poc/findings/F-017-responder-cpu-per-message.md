# F-017 — `cpu_ns_per_msg` of a responder does not count the responses it sends

**Where.** `src/peer/runner.cc`, the summary's window figures: `handled = (b.tx_msgs - a.tx_msgs) + d_rx`
divides the window's CPU (`cpu_ns_per_msg`) and, with the bytes, `cpu_ns_per_byte`. `tx_msgs_` counts the load a
peer generates (`handle_terminal` of its own messages); the responses of a `reqresp` responder are counted in
`responses_sent_` only. The field is defined per message sent plus message received (`docs/peer-summary.md`,
[`cpu_ns_per_message`](../../../docs/metrics/09-cpu-efficiency.md#cpu_ns_per_message): "a message is one `send()`
or one `receive()` of the application"), so at the responder it counts half of the messages and reads twice the
value the definition gives; the requester (one send and one receive per request) is right. Found while taking
the CPU per request of both ends for the P2 report: the two ends' `cpu_ns_per_msg` of one run differ by a factor
of about 1.8 (70 µs against 38 µs) although both processes spend about the same CPU.

**Witness.** `tools/witnesses/F-017/run.sh` (current build): 5000 requests of 4 KiB, 16 open; output (also
`expected.txt`):

```
runs clean: yes
responder sent responses: yes
requester cpu_ns_per_msg is the CPU over messages sent plus received: yes
responder cpu_ns_per_msg is the CPU over messages sent plus received: no
responder cpu_ns_per_msg is the CPU over the requests received only: yes
```

**Status: confirmed (wrong answer in a reported field), open.** Not fixed in P2-S7 (a phase close changes no
product code). The fix is to count the responses sent in `handled` and `handled_bytes`; the test that holds it is
a run check on a `reqresp` pair (the CPU of each end over `tx_messages + responses_sent + rx_messages` equals its
`cpu_ns_per_msg`), next to `cpu_per_msg_per_byte`. Until then the CPU per request of a responder is its
`cpu_user_s + cpu_system_s` over the requests it received; the P2 report takes it that way. Kind: bug.
