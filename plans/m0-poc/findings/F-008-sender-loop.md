# F-008 — Sender loop timing and error handling

**Where.** `sender_send_messages` sleeps 1 ms when there is nothing to send;
confirmations are only prepared at the top of each loop iteration, so an idle
receiver sends them with up to ~1 ms added delay. On `sendmmsg` errors
EAGAIN/EINTR/ECONNREFUSED the loop retries immediately without back-off or
limit; other errors `exit()` the process.

**Consequence.** Latency floor for confirmation time; CPU spin when the peer is
down. Matters for P2 latency numbers: measure, do not "fix" in P1 (Q-002).
