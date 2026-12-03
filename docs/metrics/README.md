# Metrics catalogue

Generated from the pages in this folder by `tools/gen_metrics_index.py`; do not edit.

Every metric is defined once, on one page: what it is (a formula), its unit, where it is measured, what
collecting it costs, and the invariant check that fails when the definition is violated. The conventions
all pages share (windows, clocks, notation, the three places a number can come from, what `available`,
`partly` and `not available` mean) are on [00-conventions.md](00-conventions.md).

## Pages

| # | Page | Metrics | Content |
| --- | --- | --- | --- |
| 00 | [Conventions](00-conventions.md) | 0 | What every page of the catalogue assumes: where a number comes from, the window rates are taken over, the clock, the notation, and what the status of a metric means. |
| 01 | [Throughput](01-throughput.md) | 6 | Rates on the wire and of messages, over the window: what moves, whether or not it was useful. |
| 02 | [Goodput](02-goodput.md) | 5 | Unique application messages and payload bytes the receiving application got, verified, over the window; anything weaker is a wire rate. |
| 03 | [Latency](03-latency.md) | 7 | How long a message takes: one-way, until its confirmation, until its delivery confirmation, and the round trip of a request, with the clock and the effect of a stall stated for each. |
| 04 | [Tail latency](04-tail-latency.md) | 5 | The percentiles of each latency kind: p50, p90, p95, p99, p99.9 and the maximum, and how far the estimate can be from the true percentile. |
| 05 | [Reliability](05-reliability.md) | 8 | What was lost, retransmitted, duplicated, reordered or left undelivered, in datagrams and in messages. |
| 06 | [Recovery](06-recovery.md) | 5 | How long a loss takes to repair and how many tries it needs: retransmission latency, retry count, recovery time after a burst of loss or an outage. |
| 07 | [Protocol overhead](07-protocol-overhead.md) | 5 | The bytes on the wire that are not first transmissions of the application's payload: headers, confirmations, heartbeats and retransmissions. |
| 08 | [Resources](08-resources.md) | 6 | CPU, memory and queues the run uses: per-thread CPU, resident memory, allocations and the sizes of the library's queues. |
| 09 | [CPU efficiency](09-cpu-efficiency.md) | 5 | CPU spent per message and per byte, per request, and per core: how much processor a unit of work costs. |
| 10 | [Kernel](10-kernel.md) | 8 | What happens between the library and the network card: socket drops, system call frequency, batch sizes, context switches, socket buffer sizes. |
| 11 | [Stability](11-stability.md) | 3 | Whether the rate holds: its variance over the run, stalls, and the fairness between peers. |
| 12 | [Internal state](12-internal-state.md) | 7 | The amount of state the library holds now: pending transmissions, pending confirmations, incomplete messages, delivery queue, and the two watermarks. |
| 13 | [Run verdicts](13-verdicts.md) | 7 | Whether the numbers of a run may be believed: seven verdicts, each a pass, a fail, unavailable or not applicable, written at the end of every `mdp_peer` run. |

## Metrics

| Metric | Page | Unit | Measured | Status | Check |
| --- | --- | --- | --- | --- | --- |
| [`tx_packets_per_s`](01-throughput.md#tx_packets_per_s) | 01 | datagrams per second | peer (rate over the window); library (`tx_packets`, any interval from the time series) | available | `packet_classes_sum`, `rate_matches_counts` |
| [`rx_packets_per_s`](01-throughput.md#rx_packets_per_s) | 01 | datagrams per second | peer (rate over the window); library (`rx_packets`) | available | `packet_classes_sum`, `rate_matches_counts` |
| [`tx_bytes_per_s`](01-throughput.md#tx_bytes_per_s) | 01 | bytes per second | library (`tx_bytes`, from the time series of two samples) | partly | `packet_classes_sum` |
| [`rx_bytes_per_s`](01-throughput.md#rx_bytes_per_s) | 01 | bytes per second | library (`rx_bytes`, from the time series of two samples) | partly | `packet_classes_sum` |
| [`messages_per_s`](01-throughput.md#messages_per_s) | 01 | messages per second | peer | available | `rate_matches_counts` |
| [`payload_bytes_per_s`](01-throughput.md#payload_bytes_per_s) | 01 | gigabytes per second, gigabits per second | peer | available | `rate_matches_counts` |
| [`goodput_messages_per_s`](02-goodput.md#goodput_messages_per_s) | 02 | messages per second | peer (receiver) | available | `goodput_label_conditions`, `delivered_le_sent`, `exactly_once` |
| [`goodput_payload_bytes_per_s`](02-goodput.md#goodput_payload_bytes_per_s) | 02 | gigabytes per second | peer (receiver) | available | `goodput_label_conditions`, `delivered_le_sent` |
| [`requests_per_s`](02-goodput.md#requests_per_s) (headline) | 02 | requests per second | peer (requester) | available | `goodput_label_conditions`, `message_conservation` |
| [`messages_confirmed_received`](02-goodput.md#messages_confirmed_received) | 02 | messages | library (instance and peer); peer (`tx_confirmed`, load messages only) | available | `delivered_le_sent`, `message_conservation` |
| [`messages_delivered_by_peer`](02-goodput.md#messages_delivered_by_peer) | 02 | messages | library (instance and peer) | available | `delivered_le_sent` |
| [`confirmation_time`](03-latency.md#confirmation_time) | 03 | microseconds | peer (sender) | available | `latency_histogram_consistent`, `percentiles_monotone` |
| [`delivery_confirmation_time`](03-latency.md#delivery_confirmation_time) | 03 | nanoseconds | library (stamps at the send call, the first transmission and the handling of the confirmation) | available | `library_latency_consistent`, `off_mode_no_allocation` |
| [`oneway_time`](03-latency.md#oneway_time) | 03 | microseconds | peer (receiver) | available | `latency_histogram_consistent`, `percentiles_monotone` |
| [`rtt`](03-latency.md#rtt) (headline) | 03 | microseconds | peer (requester) | available | `latency_histogram_consistent`, `percentiles_monotone` |
| [`latency_from_intended_time`](03-latency.md#latency_from_intended_time) | 03 | microseconds | peer (sender) | available | `intended_latency_not_below`, `percentiles_monotone`, `latency_histogram_consistent` |
| [`schedule_lag`](03-latency.md#schedule_lag) | 03 | messages; microseconds | peer (sender) | available | `schedule_lag_consistent` |
| [`message_trace`](03-latency.md#message_trace) | 03 | records | library | available | `library_latency_consistent`, `off_mode_no_allocation` |
| [`percentile_estimate`](04-tail-latency.md#percentile_estimate) | 04 | nanoseconds (the summary shows microseconds) | library (`mdp/histogram.h`) and peer | available | `percentile_reference` |
| [`tail_rtt`](04-tail-latency.md#tail_rtt) (headline) | 04 | microseconds | peer (requester) | available | `percentiles_monotone`, `percentile_reference` |
| [`tail_confirmation_time`](04-tail-latency.md#tail_confirmation_time) | 04 | microseconds | peer (sender) | available | `percentiles_monotone`, `percentile_reference` |
| [`tail_oneway_time`](04-tail-latency.md#tail_oneway_time) | 04 | microseconds | peer (receiver) | available | `percentiles_monotone`, `percentile_reference` |
| [`tail_library_latency`](04-tail-latency.md#tail_library_latency) | 04 | nanoseconds | library | available | `library_latency_consistent`, `percentile_reference`, `histogram_concurrent` |
| [`datagrams_lost`](05-reliability.md#datagrams_lost) | 05 | datagrams | library (all instances of the run); `filter_tx_dropped`, `filter_rx_dropped` for injected loss | available | `wire_conservation`, `packet_classes_sum` |
| [`datagrams_retransmitted`](05-reliability.md#datagrams_retransmitted) | 05 | datagrams | library | available | `retransmission_counters_ordered`, `decided_counters_consistent` |
| [`datagrams_duplicated`](05-reliability.md#datagrams_duplicated) | 05 | datagrams | library | available | `receive_side_counters_bounded` |
| [`datagrams_reordered`](05-reliability.md#datagrams_reordered) | 05 | datagrams (the count); message ids (the distance) | library | available | `receive_side_counters_bounded`, `reorder_distance_consistent` |
| [`datagrams_malformed`](05-reliability.md#datagrams_malformed) | 05 | datagrams | library | available | `packet_classes_sum`, `wire_conservation` |
| [`messages_given_up`](05-reliability.md#messages_given_up) | 05 | messages | library; peer | available | `message_conservation`, `given_up_is_not_clean` |
| [`messages_missing`](05-reliability.md#messages_missing) | 05 | messages | peer (receiver) | available | `exactly_once` |
| [`messages_duplicated_to_application`](05-reliability.md#messages_duplicated_to_application) | 05 | messages | peer (receiver) | available | `exactly_once` |
| [`retransmission_latency`](06-recovery.md#retransmission_latency) | 06 | nanoseconds | library (the sender) | available | `retransmission_latency_bound` |
| [`retry_count`](06-recovery.md#retry_count) | 06 | retransmissions per message; retransmissions per block | library (the sender) | available | `retry_count_conservation`, `library_message_conservation` |
| [`recovery_time`](06-recovery.md#recovery_time) | 06 | nanoseconds | library (the sender) | available | `recovery_time_bounds` |
| [`request_recovery_time`](06-recovery.md#request_recovery_time) (headline) | 06 | milliseconds | peer (requester) | available | `request_recovery_time` |
| [`spurious_retransmissions`](06-recovery.md#spurious_retransmissions) | 06 | datagrams | library (the receiver, and the sender's `filter_duplicated`) | available | `late_copies_bounded`, `receive_side_counters_bounded` |
| [`header_overhead`](07-protocol-overhead.md#header_overhead) | 07 | share (0 to 1) | library | available | `overhead_decomposition`, `payload_bytes_identity` |
| [`confirmation_overhead`](07-protocol-overhead.md#confirmation_overhead) | 07 | share (0 to 1) | library | available | `overhead_decomposition` |
| [`heartbeat_overhead`](07-protocol-overhead.md#heartbeat_overhead) | 07 | share (0 to 1) | library | available | `overhead_decomposition` |
| [`retransmitted_share`](07-protocol-overhead.md#retransmitted_share) (headline) | 07 | share (0 to 1) | library (the counters); peer (`retransmitted_bytes_share`, their ratio) | available | `retransmitted_share_peer_field`, `decided_counters_consistent`, `predicate_retransmitted_share` |
| [`protocol_overhead`](07-protocol-overhead.md#protocol_overhead) | 07 | share (0 to 1) | library | available | `overhead_decomposition`, `payload_bytes_identity`, `decided_counters_consistent` |
| [`cpu_utilization_process`](08-resources.md#cpu_utilization_process) | 08 | cores (CPU seconds per second) | peer | available | `cpu_threads_le_process` |
| [`cpu_utilization_thread`](08-resources.md#cpu_utilization_thread) | 08 | cores (CPU seconds per second) | peer (summary, over the run); external (`/proc/<pid>/task/*/stat`, per thread and over time) | available | `cpu_threads_le_process`, `thread_cpu_series_consistent` |
| [`rss`](08-resources.md#rss) | 08 | bytes | external (`/proc/<pid>/status`: `VmRSS` and `VmHWM`) | available | `rss_consistent` |
| [`allocations`](08-resources.md#allocations) | 08 | allocations per message; bytes per message | external (a counting `operator new` preloaded into `mdp_peer`: a `-Dcount_allocs=true` test build, `libmdp_count_allocs.so`) | available | `allocations_per_message_consistent` |
| [`reassembly_memory`](08-resources.md#reassembly_memory) | 08 | bytes | library (gauge); peer (peak) | available | `reassembly_within_limit`, `drained_gauges_zero` |
| [`queue_peak`](08-resources.md#queue_peak) | 08 | messages | library (gauges, from the time series) | partly | `gauges_sum_over_peers` |
| [`cpu_ns_per_message`](09-cpu-efficiency.md#cpu_ns_per_message) | 09 | nanoseconds per message | peer | available | `cpu_per_msg_per_byte`, `cpu_per_message_handled` |
| [`cpu_ns_per_payload_byte`](09-cpu-efficiency.md#cpu_ns_per_payload_byte) | 09 | nanoseconds per byte | peer | available | `cpu_per_msg_per_byte` |
| [`cpu_per_request`](09-cpu-efficiency.md#cpu_per_request) (headline) | 09 | nanoseconds per request | peer (both ends) | partly | `cpu_per_msg_per_byte` |
| [`messages_per_s_per_core`](09-cpu-efficiency.md#messages_per_s_per_core) | 09 | messages per CPU second | peer (`cpu_ns_per_msg`), inverted by the collectors | available | `efficiency_figures_consistent` |
| [`cycles_per_message`](09-cpu-efficiency.md#cycles_per_message) | 09 | cycles per message; cycles per byte; instructions per message | external (hardware counters, where the host permits them) | available | `efficiency_figures_consistent`, `collected_unavailable_is_not_zero` |
| [`socket_drops`](10-kernel.md#socket_drops) (headline) | 10 | datagrams | external (`/proc/net/snmp`, `/proc/net/udp`) | available | `socket_drops_consistent`, `collected_unavailable_is_not_zero` |
| [`syscall_rate`](10-kernel.md#syscall_rate) | 10 | calls per second | library (instance counters, from the time series) | available | `batch_counters_consistent` |
| [`batch_size`](10-kernel.md#batch_size) | 10 | datagrams per call | library (instance counters) | available | `batch_counters_consistent` |
| [`socket_buffer_size`](10-kernel.md#socket_buffer_size) | 10 | bytes | library (instance, fixed after construction) | available | `batch_counters_consistent` |
| [`context_switches`](10-kernel.md#context_switches) | 10 | switches | external (`/proc/<pid>/task/*/status`, summed over the threads seen) | available | `context_switches_consistent` |
| [`ip_fragmentation`](10-kernel.md#ip_fragmentation) | 10 | datagrams; fragments | external (`/proc/net/snmp`) | available | `kernel_shares_consistent` |
| [`softirq_share`](10-kernel.md#softirq_share) | 10 | ratio (0 to 1) | external (`/proc/softirqs`) | available | `kernel_shares_consistent` |
| [`socket_queues`](10-kernel.md#socket_queues) | 10 | bytes | external (`/proc/net/udp`, `ss`) | available | `kernel_shares_consistent` |
| [`throughput_variance`](11-stability.md#throughput_variance) | 11 | ratio (dimensionless) | library (CSV time series), computed by the collectors | available | `timeseries_conservation`, `stability_figures_consistent` |
| [`stalls`](11-stability.md#stalls) | 11 | intervals; milliseconds | library (CSV time series), computed by the collectors | available | `timeseries_conservation`, `stability_figures_consistent` |
| [`per_peer_fairness`](11-stability.md#per_peer_fairness) | 11 | index (1/n to 1) | peer (receiver, the `sources` array of the summary) | available | `fairness_jain_bounds` |
| [`pending_transmissions`](12-internal-state.md#pending_transmissions) | 12 | messages | library (peer and instance) | available | `gauges_sum_over_peers`, `drained_gauges_zero`, `message_conservation` |
| [`pending_confirmations`](12-internal-state.md#pending_confirmations) | 12 | entries | library (peer and instance) | available | `gauges_sum_over_peers`, `drained_gauges_zero` |
| [`incomplete_messages`](12-internal-state.md#incomplete_messages) | 12 | messages | library (peer and instance) | available | `gauges_sum_over_peers`, `drained_gauges_zero` |
| [`reassembly_bytes`](12-internal-state.md#reassembly_bytes) | 12 | bytes | library (peer and instance) | available | `gauges_sum_over_peers`, `drained_gauges_zero`, `reassembly_within_limit` |
| [`delivery_queue_length`](12-internal-state.md#delivery_queue_length) | 12 | messages | library (peer and instance) | available | `gauges_sum_over_peers`, `drained_gauges_zero` |
| [`ccmid`](12-internal-state.md#ccmid) | 12 | message id | library (per peer) | available | `watermark_order` |
| [`pccmid`](12-internal-state.md#pccmid) | 12 | message id | library (per peer) | available | `watermark_order` |
| [`integrity`](13-verdicts.md#integrity) | 13 | verdict (pass, fail, unavailable, not_applicable) | peer (the receiver) | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |
| [`unique_delivery`](13-verdicts.md#unique_delivery) | 13 | verdict | peer (the receiver) | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |
| [`loss_accounting`](13-verdicts.md#loss_accounting) | 13 | verdict | peer, against the library's counters at the end | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |
| [`bounded_memory`](13-verdicts.md#bounded_memory) | 13 | verdict | peer (resident memory from `/proc/self/statm`, gauges from the library, at every sample of the series) | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`, `confirmation_cost` |
| [`eventual_completion`](13-verdicts.md#eventual_completion) | 13 | verdict | peer, with the library's gauges at the end of the drain | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |
| [`no_library_failure`](13-verdicts.md#no_library_failure) | 13 | verdict | peer, with the library's `window_anomalies` | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |
| [`clock_sane`](13-verdicts.md#clock_sane) | 13 | verdict | peer (both clocks, at every sample of the series) | available | `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent` |

## Headline metrics

The metrics of the request/response workload (4 KiB requests, many open at once):

- [`requests_per_s`](02-goodput.md#requests_per_s): available
- [`rtt`](03-latency.md#rtt): available
- [`tail_rtt`](04-tail-latency.md#tail_rtt): available
- [`request_recovery_time`](06-recovery.md#request_recovery_time): available
- [`retransmitted_share`](07-protocol-overhead.md#retransmitted_share): available
- [`cpu_per_request`](09-cpu-efficiency.md#cpu_per_request): partly
- [`socket_drops`](10-kernel.md#socket_drops): available

## Not available

Defined, not exported yet (the library or `mdp_peer` has no counter for it, or no collector exists):

- `tx_bytes_per_s` (partly): a summary field; the rate is computed from two samples of the CSV time series
- `rx_bytes_per_s` (partly): a summary field; the rate is computed from two samples of the CSV time series
- `queue_peak` (partly): a peak per gauge in the summary; the series gives the highest sampled value, not the highest value
- `cpu_per_request` (partly): a field that divides the window's CPU by completed requests

## Invariant checks

The checks live in `tests/metrics/` and run in the test suite: `metrics_runs` applies each to fresh
loopback runs of `mdp_peer`, `metrics_selftest` breaks a counter of a recorded run in the way a defect
would and demands that the check notices, `metrics_histogram` holds the percentile estimate against an
exact reference, `timing` and `timing_alloc` hold the library's timing. A check marked *predicate* is a function of numbers for a metric that is not exported yet;
the self-test gives it an example that satisfies the definition and one that violates it.

| Check | Holds | Kind | Metrics |
| --- | --- | --- | --- |
| `allocations_per_message_consistent` | With the counting allocator: every message costs at least one allocation, the bytes allocated cover the payload the process handled, and the per-message figure is the total over the messages. | run | `allocations` |
| `batch_counters_consistent` | Every datagram goes through a counted sendmmsg/recvmmsg call; a call carries at least one datagram. | run | `syscall_rate`, `batch_size`, `socket_buffer_size` |
| `collected_unavailable_is_not_zero` | A figure that could not be collected is `available: false` with a reason and no value, never 0; a figure derived from one is unavailable too. | run | `cycles_per_message`, `socket_drops` |
| `confirmation_cost` | A confirmation entry of the receiver window (a message received, a message taken by the application) is two nodes of 56 bytes, 64 each in the allocator: the number the bounded-memory verdict explains the memory of the entries with. Held by the meson test `confirmation_cost`. | test | `bounded_memory` |
| `context_switches_consistent` | Context switches: whole numbers that add up over the threads, and a process that exchanged datagrams has switched. | run | `context_switches` |
| `cpu_per_message_handled` | The CPU of the window over the messages sent, responses sent and messages received is most of the process CPU and never more. | run | `cpu_ns_per_message` |
| `cpu_per_msg_per_byte` | Known answer for fixed sizes: both CPU figures share one numerator, so their ratio is the mean message size. | run | `cpu_ns_per_message`, `cpu_ns_per_payload_byte`, `cpu_per_request` |
| `cpu_threads_le_process` | Per-thread CPU times add up to no more than the process's, and no thread runs longer than the run. | run | `cpu_utilization_process`, `cpu_utilization_thread` |
| `decided_counters_consistent` | What the library decides to send, counted before the packet filter, agrees with what it handed to the kernel and with what the filter did: tx = decided - dropped + duplicated (a batch stop() interrupted aside); without a filter they are equal. | run | `datagrams_retransmitted`, `retransmitted_share`, `protocol_overhead` |
| `delivered_le_sent` | What the receiving applications got never exceeds what was sent, in messages and in payload bytes. | run | `goodput_messages_per_s`, `goodput_payload_bytes_per_s`, `messages_confirmed_received`, `messages_delivered_by_peer` |
| `drained_gauges_zero` | After a completed drain nothing is pending, incomplete or queued. | run | `reassembly_memory`, `pending_transmissions`, `pending_confirmations`, `incomplete_messages`, `reassembly_bytes`, `delivery_queue_length` |
| `efficiency_figures_consistent` | Per-core and per-message figures come from one set of counts: messages per CPU second times CPU per message is a second; cycles per message times messages is the per-byte figure times the bytes; datagrams per call is datagrams over calls. | run | `messages_per_s_per_core`, `cycles_per_message` |
| `exactly_once` | A run that reports verification clean delivered every message once, intact. | run | `goodput_messages_per_s`, `messages_missing`, `messages_duplicated_to_application` |
| `fairness_jain_bounds` | Jain's index of the per-source counts is in [1/n, 1], and is 1 when every source delivered the same count. | run | `per_peer_fairness` |
| `gauges_sum_over_peers` | The instance gauges are the sums over its peers. | run | `queue_peak`, `pending_transmissions`, `pending_confirmations`, `incomplete_messages`, `reassembly_bytes`, `delivery_queue_length` |
| `given_up_is_not_clean` | A message the library gave up has an unknown outcome: the run is not clean and its exit status is not 0. | run | `messages_given_up` |
| `goodput_label_conditions` | A rate is labelled goodput exactly when it counts verified messages at the receiver of a clean, drained run. | run | `goodput_messages_per_s`, `goodput_payload_bytes_per_s`, `requests_per_s` |
| `histogram_concurrent` | The concurrent histogram, written by several threads and read meanwhile, equals the single-writer histogram of the same samples; the library's timing summaries and trace hold their identities, off included. Held by the meson test `timing`. | test | `tail_library_latency` |
| `intended_latency_not_below` | Open loop: every message has an intended send time, and the latency from it is never below the latency from the build time; a closed loop has none. | run | `latency_from_intended_time` |
| `kernel_shares_consistent` | Softirq shares are ratios of counts of the same window, IP fragments are at least the datagrams fragmented, and no socket queue holds much more than its receive buffer. | run | `ip_fragmentation`, `softirq_share`, `socket_queues` |
| `late_copies_bounded` | Data that arrives for a message already received or already below the watermark (duplicates_dropped, stale_dropped) comes from a retransmission or a filter copy of the other peers. | run | `spurious_retransmissions` |
| `latency_histogram_consistent` | Latency samples are counted like the events they time, and no latency exceeds the run. | run | `confirmation_time`, `oneway_time`, `rtt`, `latency_from_intended_time` |
| `library_latency_consistent` | The library's own timing: samples are counted like the events they time (the second confirmation is not timed), confirm = queue_wait + network for every message, the instance is the sum of its peers, percentiles are ordered, and the trace counts the outcomes; off, everything is zero. | run | `delivery_confirmation_time`, `message_trace`, `tail_library_latency` |
| `library_message_conservation` | After the drain every message the application gave the library is confirmed, given up, ended by a restart or still pending, and what the senders had confirmed the receivers' applications got. | run | `retry_count` |
| `message_conservation` | After the drain every message sent is confirmed, given up, or ended by a restart; nothing is outstanding. | run | `requests_per_s`, `messages_confirmed_received`, `messages_given_up`, `pending_transmissions` |
| `off_mode_no_allocation` | Recording a sample or a trace record allocates nothing, and the library's timing sites make exactly the allocations they make with the timing off. Held by the meson test `timing_alloc`. | test | `delivery_confirmation_time`, `message_trace` |
| `overhead_decomposition` | tx_bytes is payload plus headers plus service bytes; every share is in [0, 1] and they sum to 1. | run | `header_overhead`, `confirmation_overhead`, `heartbeat_overhead`, `protocol_overhead` |
| `packet_classes_sum` | Every datagram sent or received is in exactly one class, in packets and in bytes. | run | `tx_packets_per_s`, `rx_packets_per_s`, `tx_bytes_per_s`, `rx_bytes_per_s`, `datagrams_lost`, `datagrams_malformed` |
| `payload_bytes_identity` | Known answer: with no retransmission and no fault, the payload bytes on the wire are the payload bytes the application sent. | run | `header_overhead`, `protocol_overhead` |
| `percentile_reference` | The percentile estimate of the log-linear histogram is within its stated bound of an exact sorted reference (seeded random, two-cluster, heavy-tailed data). Held by the meson test `metrics_histogram`. | test | `percentile_estimate`, `tail_rtt`, `tail_confirmation_time`, `tail_oneway_time`, `tail_library_latency` |
| `percentiles_monotone` | p50 <= p90 <= p95 <= p99 <= p99.9 <= max for every latency kind of the peer. | run | `confirmation_time`, `oneway_time`, `rtt`, `latency_from_intended_time`, `tail_rtt`, `tail_confirmation_time`, `tail_oneway_time` |
| `predicate_retransmitted_share` | The share is exactly the retransmitted bytes over the bytes the library decided to send, and lies in [0, 1]. | predicate | `retransmitted_share` |
| `rate_matches_counts` | A rate over the window never exceeds the count it is made from; the units agree. | run | `tx_packets_per_s`, `rx_packets_per_s`, `messages_per_s`, `payload_bytes_per_s` |
| `reassembly_within_limit` | The memory held by incomplete messages never exceeds max_reassembly_bytes; the peak is at least the end value. | run | `reassembly_memory`, `reassembly_bytes` |
| `receive_side_counters_bounded` | Duplicates, stale drops, queue drops and reorderings are counted among the data datagrams received. | run | `datagrams_duplicated`, `datagrams_reordered`, `spurious_retransmissions` |
| `recovery_time_bounds` | No retransmission, no episode; otherwise at least one, each at least one retransmission timeout long and within the run, and no more than there are retransmissions. | run | `recovery_time` |
| `reorder_distance_consistent` | One distance for every message that arrived below the highest id seen, each at least 1. | run | `datagrams_reordered` |
| `request_recovery_time` | After a scripted burst or outage the latest request that took a retransmission timeout completes after the last drop (never negative), not sooner than half a typical round trip, within the run, and the library saw a retransmission. | run | `request_recovery_time` |
| `retransmission_counters_ordered` | Retransmissions are part of the datagrams sent; blocks are part of the data datagrams. | run | `datagrams_retransmitted` |
| `retransmission_latency_bound` | One latency sample per retransmission decided, none below the retransmission timeout (the sum and the percentiles say so), none above the run. | run | `retransmission_latency` |
| `retransmitted_share_peer_field` | The peer's retransmitted_bytes_share is the library's retransmitted bytes over the bytes it decided to send, also when the peer's own fault filter drops or duplicates datagrams. | run | `retransmitted_share` |
| `retry_count_conservation` | Retries per message: one sample for every message that reached an outcome, and after the drain their sum is the retransmissions decided; blocks are part of their messages. | run | `retry_count` |
| `rss_consistent` | Resident memory: the peak is at least every value sampled and at least what the library holds for reassembly. | run | `rss` |
| `schedule_lag_consistent` | Open loop: a late send is a send more than 1 ms behind its intended time, and the lag maximum says so. | run | `schedule_lag` |
| `socket_drops_consistent` | Kernel drops are datagrams sent and not received, so they never exceed the datagrams lost; the host's UDP counters cover everything the run sent and received. | run | `socket_drops` |
| `stability_figures_consistent` | Rate variance and stalls recomputed from the CSV time series agree with the collected figures. | run | `throughput_variance`, `stalls` |
| `thread_cpu_series_consistent` | Per-thread CPU: grows with time, no thread above one core, threads add up to no more than the process, and the process agrees with the peer's own reading. | run | `cpu_utilization_thread` |
| `timeseries_conservation` | Counters never decrease between samples, time never goes back, and the interval rates add up to the final count. | run | `throughput_variance`, `stalls` |
| `verdict_fixtures` | The verdicts on recorded runs of mdp_peer, including leaking, stalled, corrupting and duplicating ones, and on those runs seen slower or faster, with a clock step, with a series cut short or a limit broken; verify_run.py on files. Held by the meson test `verdict_fixtures`. | test | `integrity`, `unique_delivery`, `loss_accounting`, `bounded_memory`, `eventual_completion`, `no_library_failure`, `clock_sane` |
| `verdict_mutations` | Each mutation of a -Dmutations=true build (skip dedup, corrupt a byte after the checksum, leak a buffer per message, stall the drain) is caught by the verdict meant for it and only by plausible others, and the run is ineligible; the same build unmutated, and every scenario, pass. Held by the meson test `mutation`. | test | `integrity`, `unique_delivery`, `loss_accounting`, `bounded_memory`, `eventual_completion`, `no_library_failure`, `clock_sane` |
| `verdict_rules` | Every rule of the run verdicts fails alone on constructed evidence, the memory and clock series are judged as specified, the same run at another speed gives the same verdicts, and the receiver's accounting agrees with the oracle on seeded fault patterns. Held by the meson test `verdicts`. | test | `integrity`, `unique_delivery`, `loss_accounting`, `bounded_memory`, `eventual_completion`, `no_library_failure`, `clock_sane` |
| `verdicts_consistent` | The verdict document of a run says what the summary says: the exit status, the failure text, the label of the rates and the counts. | run | `integrity`, `unique_delivery`, `loss_accounting`, `bounded_memory`, `eventual_completion`, `no_library_failure`, `clock_sane` |
| `watermark_order` | A watermark announced by a peer is never ahead of what that peer holds; both only grow. | run | `ccmid`, `pccmid` |
| `wire_conservation` | On a closed loopback run nothing arrives that was not sent; without faults no data datagram is lost. | run | `datagrams_lost`, `datagrams_malformed` |
