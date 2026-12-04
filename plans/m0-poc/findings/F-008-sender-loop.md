# F-008 — Sender loop timing and error handling

**Where.** `sender_send_messages` sleeps 1 ms when there is nothing to send;
confirmations are only prepared at the top of each loop iteration, so an idle
receiver sends them with up to ~1 ms added delay. On `sendmmsg` errors
EAGAIN/EINTR/ECONNREFUSED the loop retries immediately without back-off or
limit; other errors `exit()` the process.

**Consequence.** Latency floor for confirmation time; CPU spin when the peer is
down. Matters for P2 latency numbers: measure, do not "fix" in P1 (Q-002).

**Status: confirmed for the latency floor; the error-spin part was not reproduced.** Output of `tools/witnesses/F-008/run.sh` (also `expected.txt`):

```
at least 100 confirmation latencies measured: yes
median confirmation latency above 0.3 ms: yes
median confirmation latency at least 2x the plain echo median: yes
p90 confirmation latency above 0.8 ms (1 ms loop sleep): yes
sender to a closed port printed ECONNREFUSED/EAGAIN retries: no
sender to a closed port keeps sending (no back-off or error): yes
```

Confirmation latency of an idle receiver: median about 1.0 ms, p90 about
1.5 ms against about 0.3 ms for a plain UDP echo in the same process (numbers on
stderr; one machine, powersave governor). The retry paths for
ECONNREFUSED/EAGAIN are not reachable on this socket: sending to a closed
loopback port reports nothing (unconnected UDP socket without error queue), so
the sender simply keeps sending at full rate. The unbounded retry stays a
reading of the code. Kind: performance.

**P4-S8.** The sleep is the only one in the library's threads (`sender.cc`). It is the round trip floor of the request/response loop: 782 requests/s at 1 open with every library thread 0.03 busy, and with the sleep set to 20 microseconds in a scratch copy 6540 requests/s at 1 open and 2.4 times at 64 open (33.9 to 81.8 thousand); none one-way, -9 % at 1024 open
(orientation only, profile `balanced`; [bottlenecks.md](../p4-baseline/bottlenecks.md) B-1, `results/profiles/reqresp_open1/`).
