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

**Status: fixed at the start of P3, regression ([regressions.md](regressions.md)).** `handled` and `handled_bytes` count
the responses sent (`src/peer/runner.cc`). Held by the scenario `responder_cpu_per_message` of `tests/peer/run_peer_tests.py`
and by the run check `cpu_per_message_handled` (the CPU of the window over the messages sent, the responses sent and the
messages received is most of the process CPU and never more; the unfixed responder read 1.9 of it). Kind: bug.
