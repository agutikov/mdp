# Latency

How long a message takes: one-way, until its confirmation, until its delivery confirmation, and the round trip of a request, with the clock and the effect of a stall stated for each.

All four kinds are differences of `steady_clock` readings (see [conventions](00-conventions.md)). Each is a distribution, summarised in [tail latency](04-tail-latency.md); this page defines what one sample is.

**What a stall does.** A stall is a period in which the network, the peer or the library does not progress.

| Kind | In a closed loop (at most $n$ requests open) | In an open loop (messages at fixed intended times) |
| --- | --- | --- |
| confirmation, one-way, round trip | the messages in flight during the stall show the stall; no new message is sent while all $n$ slots are taken, so the stall is sampled $n$ times, not once per intended message (coordinated omission) | the schedule goes on: late messages are sent at once; a message's time is counted from the moment it is built, not from its intended time, so the wait behind the schedule is not in the sample |
| what says how much is missed | `outstanding` in the summary | `late_sends`, `schedule_lag_max_us` |

A latency that counts from the intended send time (the true wait of a message that should have been sent) is `latency_from_intended_time`. The library's own stamps (send call, first transmission, confirmation, receive queue) are `delivery_confirmation_time` and `message_trace`.

### `confirmation_time`

Time from the sender building the message and calling `send()` to the peer's handling of the event `received_by_peer`: $t_\text{event} - t_\text{send}$. It includes any wait for queue space (a `send()` refused with `queue_full` is retried; the stamp is the first attempt), the retransmissions of a lost datagram, and the delay of the event thread. Both readings are the sender's clock, so it is valid across hosts.

- **Unit:** microseconds
- **Measured:** peer (sender)
- **Names:** `confirm_count`, `confirm_us_mean`, `confirm_us_p50`, `confirm_us_p90`, `confirm_us_p95`, `confirm_us_p99`, `confirm_us_p999`, `confirm_us_max`, `tx_confirmed`
- **Status:** available
- **Cost:** one clock reading per message at build and one at the event, one histogram insertion
- **Check:** `latency_histogram_consistent`, `percentiles_monotone`

### `delivery_confirmation_time`

Time from the `send()` call to the library's handling of the peer's confirmation of receipt, which is the event `received_by_peer`: the message is in the peer's application memory and the sender may release its buffer. It is split in two: `queue_wait` (the call to the sender thread taking the message from its queue for its first datagram, measured to the start of that round of the sender thread, or to the call itself if the call came later) and `network` (from there to the confirmation), so that for every message $\text{confirm} = \text{queue\_wait} + \text{network}$ and the sums of the three histograms agree exactly. Only messages the peer confirmed are timed; the second, delivered confirmation is not timed. The stamps are `steady_clock` readings the library already takes; the histograms exist only with `latency_histograms=true`, per peer and for the instance. The time to the event handled by the application (`confirmation_time`) is never smaller for the same message.

- **Unit:** nanoseconds
- **Measured:** library (stamps at the send call, the first transmission and the handling of the confirmation)
- **Names:** `latency_histograms`, `latency`, `queue_wait`, `confirm`, `network`, `count`, `sum_ns`, `messages_confirmed_received`
- **Status:** available
- **Cost:** one test per event when off; with `latency_histograms=true` three histogram insertions per confirmed message and per scope (peer, instance), no allocation, about 16 KiB per peer
- **Check:** `library_latency_consistent`, `off_mode_no_allocation`

### `oneway_time`

Time from the sender building a message to the receiving peer having taken it from `receive()`: $t_\text{received} - t_\text{send\_ts}$, where `send_ts` is carried in the message. It needs the clock of both ends, so it is **valid only when both peers run on one host** (loopback, network namespaces); on separate hosts report confirmation time and round trip time only. It is recorded for the data and request messages a peer receives.

- **Unit:** microseconds
- **Measured:** peer (receiver)
- **Names:** `oneway_count`, `oneway_us_mean`, `oneway_us_p50`, `oneway_us_p90`, `oneway_us_p95`, `oneway_us_p99`, `oneway_us_p999`, `oneway_us_max`
- **Status:** available
- **Cost:** one clock reading per message received, one histogram insertion
- **Check:** `latency_histogram_consistent`, `percentiles_monotone`

### `rtt`

Round trip time of a request: from the requester building the request to its verified response reaching it, $t_\text{response} - t_\text{request}$ (the request's `send_ts` returns in the response). It contains the request's way, the responder's queueing and application time, the response's way, and every retransmission on either way. One clock only, so valid across hosts.

- **Unit:** microseconds
- **Measured:** peer (requester)
- **Names:** `rtt_count`, `rtt_us_mean`, `rtt_us_p50`, `rtt_us_p90`, `rtt_us_p95`, `rtt_us_p99`, `rtt_us_p999`, `rtt_us_max`, `responses_received`
- **Status:** available
- **Cost:** one clock reading per response, one histogram insertion
- **Check:** `latency_histogram_consistent`, `percentiles_monotone`
- **Headline:** yes

### `latency_from_intended_time`

For an open loop with the intended send time $t_i = t_0 + i/r$ of message $i$: $t_\text{event} - t_i$, for the received confirmation (`confirm_intended_*`) and for the response of a request (`rtt_intended_*`). It is never below the latency from the build time, and the difference is the lag of the schedule. Reported next to the uncorrected figure so that a stall of the generator does not hide a stall of the system. A closed loop has no intended time: the histograms have no samples.

- **Unit:** microseconds
- **Measured:** peer (sender)
- **Names:** `confirm_intended_count`, `confirm_intended_us_mean`, `confirm_intended_us_p50`, `confirm_intended_us_p90`, `confirm_intended_us_p95`, `confirm_intended_us_p99`, `confirm_intended_us_p999`, `confirm_intended_us_max`, `rtt_intended_count`, `rtt_intended_us_mean`, `rtt_intended_us_p50`, `rtt_intended_us_p90`, `rtt_intended_us_p95`, `rtt_intended_us_p99`, `rtt_intended_us_p999`, `rtt_intended_us_max`
- **Status:** available
- **Cost:** one clock reading already taken per message, one histogram insertion per confirmed message
- **Check:** `intended_latency_not_below`, `percentiles_monotone`, `latency_histogram_consistent`

### `schedule_lag`

Open loop only: how far the generator ran behind its schedule. `late_sends` counts messages sent more than 1 ms after their intended time; `schedule_lag_max_us` is the largest delay behind an intended time. Both are 0 in a closed loop. A run with late sends measures its generator as much as the system.

- **Unit:** messages; microseconds
- **Measured:** peer (sender)
- **Names:** `late_sends`, `schedule_lag_max_us`, `mode`
- **Status:** available
- **Cost:** one comparison per message
- **Check:** `schedule_lag_consistent`

### `message_trace`

A ring of the last `message_trace_capacity` messages, one record per message that reached an outcome at the sender (confirmed, timed out, ended by a restart) and one per message `receive()` returned, with its stamps: the call, the first transmission and the outcome, or the entry into the receive queue and the return of `receive()`. When the ring is full the oldest record is overwritten and counted. It is for analysis after a run (`context::message_trace()`); it is off by default and then allocates nothing.

- **Unit:** records
- **Measured:** library
- **Names:** `message_trace_capacity`, `trace`, `capacity`, `records`, `overwritten`
- **Status:** available
- **Cost:** off: one test per event; on: a short lock and 56 bytes copied per message, memory fixed at capacity times 56 bytes
- **Check:** `library_latency_consistent`, `off_mode_no_allocation`
