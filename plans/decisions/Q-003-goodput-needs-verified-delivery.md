# Q-003 — Throughput is reported as goodput only with verified delivery

**Decision.** No number is called goodput unless the receiving application
actually got the message (delivery queue implemented), payloads were verified,
each message was delivered once, and the run drained to completion after the
generator stopped. Numbers from runs without that verification are labelled
"packets/s on the wire".

**Why.** R-8: the original code does not enqueue received messages and does
not retransmit data, so its current rates are not message goodput.
