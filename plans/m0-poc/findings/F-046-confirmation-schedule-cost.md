# F-046 — the responder's send thread spends its time in the ordered containers of the confirmation schedule: one-way 1 KiB with `delivered_repeats` 1 runs at 1.6 times the rate of the default 5

**Kind:** performance (the library as left by P1; nothing is changed, R-9). **Status:** confirmed (`tools/witnesses/F-046`), open: found by P4-S8 (`oneway_cores4`, `oneway_cores4_delivered1`).

One-way 1 KiB messages, closed loop with 4096 open, 4 CPUs, loopback (orientation only, profile `balanced`, governor `powersave`; `results/profiles/oneway_cores4/`). Every thread of both processes is at most 0.51 busy, yet the rate is flat at about 250 thousand messages/s
and a smaller window does not lower it (1024 open: 276 thousand datagrams/s, 4096: 251, 16 384: 192: the rate is not window over latency). The responder's send thread (`mdp-send`, 0.51 busy) has 96.5 % of its user-space samples inside `mdp::receiver_window::poll`, and the leaves
are `std::set`/`std::map` operations (`_M_lower_bound`, insert, erase, `_Rb_tree_increment`): the schedule of the confirmations (received, delivered, each sent again with a back-off) is an ordered set keyed by the time an entry is due and ordered maps keyed by message id,
and an entry leaves and enters the set at each of its sends.
The responder sends 4.8 confirmation entries again per message (`retransmissions_confirmation`; the delivered confirmation is sent `delivered_repeats` = 5 times after its first send, "nothing acknowledges it").
With `delivered_repeats=1` the same job runs at 408 thousand datagrams/s (median of 3 takes; default 251; ranges 385-410 and 239-264), the send thread at 0.79 microseconds of CPU per message against 1.93, and 1.14 entries again per message. With 16 senders into one receiver the send thread's cost
per message is 3.14 microseconds and 7.6 entries again per message (`results/profiles/oneway_senders16/`): the same container work with more peers, which is where F-041's flat aggregate and the busiest library thread are.
At 1024 open 4 KiB request/response the same key gives +11 % (245 against 221 thousand datagrams/s, 3 takes each; `reqresp_open1024_delivered1`).

```
$ tools/witnesses/F-046/run.sh
responder send thread: more than 80 percent of its samples in receiver_window::poll: yes
rate with delivered_repeats=1 at least 1.3 times the rate with the default: yes
```

**What is not known.** What bounds the one-way rate once the responder's send thread is cheaper (with `delivered_repeats=1` the busiest thread is the requester's `mdp-send` at 0.56); whether the two library threads of the responder wait for each other on the peer's mutex while `poll` holds it
(0.2 futex calls per message in the strace pass; `perf lock` needs root: the owner's command is on the S8 page, not run). The sample counts are user space only (`kernel.perf_event_paranoid` 2).

**Consequence.** Candidate B-4 of the S8 list; the key is a configuration lever with a price (a confirmation lost with `delivered_repeats` 1 is not repeated, so a sender waits for its delivery timeout). Nothing here is a wrong answer.
