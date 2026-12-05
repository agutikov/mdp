# Run record

Generated from the schemas of its parts and `tools/collect/fields.py` by `tools/gen_run_schema.py`; do not edit.

A run is a folder with two files. `run.json` is one record of everything the run produced: what it ran on, for every
peer the summary `mdp_peer` wrote, what the collectors read of its process and the host, its verdicts, and the verdicts
of the run. `series.csv` is the statistics time series of every peer, one row per sample and scope. The machine-readable
form of both is [run-schema.json](run-schema.json) (record layout version 2); `tools/validate_run.py DIR` checks a
run against it: an unknown field, a missing field or a value of the wrong kind is an error.

A figure of the collectors or of the fingerprint is a number, or `{"available": false, "reason": "..."}` when it could
not be collected: a missing source is never written as zero. A peer run without collectors has `collectors` unavailable.

Versions of the parts: summary 3, statistics 12, verdicts 1, collectors 1, fingerprint 1.

## `run.json`

| Field | Meaning |
| --- | --- |
| `run_schema` | Version of this record layout |
| `fingerprint` | What the run ran on: kernel, CPU, power, build, source revision (fingerprint.py) |
| `peers` | One entry per mdp_peer process of the run |
| `verdicts` | The verdicts of the run, the peers' verdicts put together: a verdict is a fail if it failed at any peer, unavailable if it could not be judged at one, a pass if some peer passed it, not applicable if none had the role |
| `bench` | What the benchmark runner knew about the run (tools/bench/run.py): sweep, variant, value, repeat, CPUs, power state, flags and eligibility; absent from a run taken by hand |
| `series` | The time series of the run: a CSV file next to run.json, one row per sample and scope of every peer |

`peers[]` has

| Field | Meaning |
| --- | --- |
| `name` | Name of the peer in this run; the `run_peer` column of series.csv |
| `summary` | The summary mdp_peer wrote (peer-summary.md), with the library statistics under `stats` |
| `collectors` | What the collectors read of the process and the host (run-record.md), or unavailable when none was attached |
| `verdicts` | The verdicts of this peer (mdp_peer --verdicts), with their evidence |

`verdicts` has `eligible`, `failed`, `unavailable` and `verdicts` (the status of each verdict: `integrity`, `unique_delivery`, `loss_accounting`, `bounded_memory`, `eventual_completion`, `no_library_failure`, `clock_sane`).

The parts are described where their sources are:

| Part | Where |
| --- | --- |
| `peers[].summary` | [peer-summary.md](peer-summary.md): every field with its unit, the metrics that define it and whether it is valid on one host only; `stats` is the library statistics ([statistics.md](statistics.md), [stats-schema.json](stats-schema.json)) |
| `peers[].verdicts` | [metrics/verdict-fields.md](metrics/verdict-fields.md), definitions in [metrics/13-verdicts.md](metrics/13-verdicts.md) |
| `peers[].collectors` | below |
| `fingerprint` | below |
| `bench` | below |
| `series.csv` | below |

## `series.csv`

Header `run_peer,schema,t_ms,scope,peer,address,...`, then one row per sample of every peer, in the order of `peers`. The statistics time series of mdp::stats_csv_writer for every peer, one after the other: `run_peer` names the peer (a name of `peers`) and the other columns are those of stats-schema.json.

| Column | Unit | Definition | Meaning |
| --- | --- | --- | --- |
| `run_peer` | text |  | Name of the peer the row belongs to (`peers[].name` of run.json) |
| `schema` | version |  | Statistics schema version |
| `t_ms` | milliseconds |  | Time since the peer's writer was created, milliseconds |
| `scope` | text |  | `instance` (the whole instance) or `peer` (one peer of it) |
| `peer` | number |  | Peer number (scope peer; empty for the instance) |
| `address` | text |  | Peer address, ip:port (scope peer) |
| `tx_packets` | datagrams | [`tx_packets_per_s`](metrics/01-throughput.md#tx_packets_per_s), [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`throughput_variance`](metrics/11-stability.md#throughput_variance), [`stalls`](metrics/11-stability.md#stalls) | Datagrams sent |
| `tx_bytes` | bytes | [`tx_bytes_per_s`](metrics/01-throughput.md#tx_bytes_per_s), [`header_overhead`](metrics/07-protocol-overhead.md#header_overhead), [`confirmation_overhead`](metrics/07-protocol-overhead.md#confirmation_overhead), [`heartbeat_overhead`](metrics/07-protocol-overhead.md#heartbeat_overhead), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Bytes sent, headers included |
| `tx_data_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted), [`header_overhead`](metrics/07-protocol-overhead.md#header_overhead), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Data datagrams sent (messages that fit one datagram, and blocks of larger ones) |
| `tx_data_bytes` | bytes | [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Bytes of data datagrams sent |
| `tx_confirmation_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`confirmation_overhead`](metrics/07-protocol-overhead.md#confirmation_overhead) | Confirmation datagrams sent |
| `tx_confirmation_bytes` | bytes | [`confirmation_overhead`](metrics/07-protocol-overhead.md#confirmation_overhead), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Bytes of confirmation datagrams sent |
| `tx_heartbeat_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`heartbeat_overhead`](metrics/07-protocol-overhead.md#heartbeat_overhead) | Heartbeat datagrams sent |
| `tx_heartbeat_bytes` | bytes | [`heartbeat_overhead`](metrics/07-protocol-overhead.md#heartbeat_overhead), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Bytes of heartbeat datagrams sent |
| `tx_closing_packets` | datagrams |  | Closing notices sent (service datagrams telling a peer this instance is stopping and which message ids it refused) |
| `tx_closing_bytes` | bytes |  | Bytes of closing notices sent |
| `rx_packets` | datagrams | [`rx_packets_per_s`](metrics/01-throughput.md#rx_packets_per_s), [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`throughput_variance`](metrics/11-stability.md#throughput_variance), [`stalls`](metrics/11-stability.md#stalls) | Datagrams received |
| `rx_bytes` | bytes | [`rx_bytes_per_s`](metrics/01-throughput.md#rx_bytes_per_s) | Bytes received, headers included |
| `rx_data_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated) | Well-formed data datagrams received |
| `rx_data_bytes` | bytes |  | Bytes of well-formed data datagrams received |
| `rx_confirmation_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost) | Well-formed confirmation datagrams received |
| `rx_confirmation_bytes` | bytes |  | Bytes of well-formed confirmation datagrams received |
| `rx_heartbeat_packets` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost) | Well-formed heartbeat datagrams received |
| `rx_heartbeat_bytes` | bytes |  | Bytes of well-formed heartbeat datagrams received |
| `rx_closing_packets` | datagrams |  | Well-formed closing notices received |
| `rx_closing_bytes` | bytes |  | Bytes of well-formed closing notices received |
| `rx_other_packets` | datagrams | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Service datagrams of an unknown type received |
| `rx_other_bytes` | bytes |  | Bytes of service datagrams of an unknown type received |
| `rx_malformed_packets` | datagrams | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Malformed datagrams received (sum of the reasons) |
| `rx_malformed_bytes` | bytes | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Bytes of malformed datagrams received |
| `malformed_short_header` | datagrams | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Malformed: datagram shorter than the message header |
| `malformed_size_exceeds_datagram` | datagrams |  | Malformed: declared size larger than the bytes received |
| `malformed_confirmation_size` | datagrams |  | Malformed: size of a confirmation or closing notice is not a multiple of 8, below its minimum (confirmation 16, closing notice 8) or above block_size |
| `malformed_flags` | datagrams | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Malformed: illegal flag combination or reserved field |
| `malformed_checksum` | datagrams | [`datagrams_malformed`](metrics/05-reliability.md#datagrams_malformed) | Malformed: checksum mismatch |
| `malformed_id` | datagrams |  | Malformed: message id 0 or beyond the id space |
| `malformed_empty_message` | datagrams |  | Malformed: data message of size 0 |
| `malformed_block` | datagrams |  | Malformed: block datagram or blocks entry that contradicts itself (empty block, block index beyond the message, bitmap beyond the datagram) |
| `messages_sent` | datagrams |  | Data datagrams handed to the kernel (a large message is one per block) |
| `messages_received` | datagrams | [`pending_confirmations`](metrics/12-internal-state.md#pending_confirmations) | Data datagrams received, packet level (duplicates and blocks included) |
| `blocks_sent` | datagrams | [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted) | Block datagrams of larger messages handed to the kernel, retransmissions included |
| `blocks_retransmitted` | datagrams | [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted) | Block datagrams sent again (a subset of blocks_sent) |
| `blocks_received` | datagrams |  | Well-formed block datagrams received |
| `blocks_duplicate` | datagrams | [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated) | Blocks dropped because the block was already present (the progress report is repeated) |
| `blocks_mismatch` | datagrams |  | Blocks dropped because the message size or block length differs from the earlier blocks of the message |
| `blocks_oversized` | datagrams |  | Blocks of a new message dropped because it exceeds max_message_size |
| `blocks_dropped_limit` | datagrams |  | Blocks of a new message dropped unconfirmed because max_incomplete_messages or max_reassembly_bytes was reached |
| `reassemblies_expired` | messages |  | Incomplete messages released after reassembly_timeout without a new block |
| `messages_delivered` | messages | [`throughput_variance`](metrics/11-stability.md#throughput_variance), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Messages handed to the application by receive() |
| `messages_confirmed_received` | messages | [`messages_confirmed_received`](metrics/02-goodput.md#messages_confirmed_received), [`messages_delivered_by_peer`](metrics/02-goodput.md#messages_delivered_by_peer), [`delivery_confirmation_time`](metrics/03-latency.md#delivery_confirmation_time), [`retry_count`](metrics/06-recovery.md#retry_count), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Confirmation entries received for messages we sent |
| `messages_confirmed_delivered` | messages | [`messages_delivered_by_peer`](metrics/02-goodput.md#messages_delivered_by_peer) | Delivered-to-application confirmations received for messages we sent |
| `messages_timed_out` | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up), [`retry_count`](metrics/06-recovery.md#retry_count), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Messages abandoned after the retransmission limit |
| `messages_delivery_timed_out` | messages |  | Received-confirmed messages whose delivered-confirmation did not arrive in time |
| `messages_peer_restarted` | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up), [`retry_count`](metrics/06-recovery.md#retry_count), [`loss_accounting`](metrics/13-verdicts.md#loss_accounting) | Messages ended because the peer started a new run before confirming them (outcome unknown) |
| `messages_refused_by_peer` | messages | [`retry_count`](metrics/06-recovery.md#retry_count) | Messages ended because the peer was closing and refused them (known not delivered: the peer did not store them) |
| `messages_refused_closing` | messages |  | Data datagrams of new messages refused while this instance is closing: not stored, not confirmed (a retransmission counts again) |
| `peers_refused_closing` | events |  | Datagrams from an address with no peer record dropped while this instance is closing: no record is made, nothing is sent |
| `messages_dropped_at_stop` | messages |  | Confirmed messages still in the delivery queue when stop() ran out of time for the application: dropped, never returned by receive() |
| `messages_datagram_exceeds_mtu` | messages | [`retry_count`](metrics/06-recovery.md#retry_count) | Messages ended because a datagram to the peer was larger than the path MTU (outcome unknown) |
| `datagrams_refused_mtu` | datagrams |  | Datagrams the kernel refused as larger than the path MTU (EMSGSIZE): not sent, never fragmented |
| `peers_refused_mtu` | events |  | Times a peer was refused for data because the largest datagram does not fit the path to it (connect(), first contact, or a datagram refused by the kernel) |
| `retransmissions_data` | datagrams | [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted), [`retry_count`](metrics/06-recovery.md#retry_count) | Data message retransmissions |
| `tx_decided_packets` | datagrams | [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share) | Datagrams the sender decided to send, counted before the packet filter (a dropped one is in it, a duplicate is not) |
| `tx_decided_bytes` | bytes | [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share) | Bytes of those datagrams, headers included |
| `tx_decided_retransmission_packets` | datagrams | [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted), [`retransmission_latency`](metrics/06-recovery.md#retransmission_latency), [`retry_count`](metrics/06-recovery.md#retry_count), [`recovery_time`](metrics/06-recovery.md#recovery_time), [`spurious_retransmissions`](metrics/06-recovery.md#spurious_retransmissions), [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Data datagrams among them that were sent again |
| `tx_decided_retransmission_bytes` | bytes | [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share), [`protocol_overhead`](metrics/07-protocol-overhead.md#protocol_overhead) | Bytes of those data datagrams, headers included |
| `confirmations_ignored` | entries | [`messages_confirmed_received`](metrics/02-goodput.md#messages_confirmed_received) | Confirmation entries for messages that were not waiting for one |
| `window_anomalies` | events | [`no_library_failure`](metrics/13-verdicts.md#no_library_failure) | Sender window misuse detected (non-monotone ids or watermark); nothing is claimed |
| `retransmissions_confirmation` | entries | [`datagrams_retransmitted`](metrics/05-reliability.md#datagrams_retransmitted) | Confirmation entries sent again |
| `duplicates_dropped` | messages | [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated), [`spurious_retransmissions`](metrics/06-recovery.md#spurious_retransmissions) | Duplicate data messages dropped (their confirmation is repeated) |
| `stale_dropped` | messages | [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated), [`spurious_retransmissions`](metrics/06-recovery.md#spurious_retransmissions) | Data messages dropped because the peer's watermark had passed them |
| `rx_queue_full` | messages | [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated), [`delivery_queue_length`](metrics/12-internal-state.md#delivery_queue_length) | Data messages dropped unconfirmed because the delivery queue was full |
| `filter_tx_dropped` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost), [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share) | Datagrams the packet filter dropped on the way out |
| `filter_rx_dropped` | datagrams | [`datagrams_lost`](metrics/05-reliability.md#datagrams_lost) | Datagrams the packet filter dropped on the way in |
| `filter_corrupted` | datagrams |  | Datagrams the packet filter changed by one bit (either direction) |
| `filter_duplicated` | datagrams | [`datagrams_duplicated`](metrics/05-reliability.md#datagrams_duplicated), [`spurious_retransmissions`](metrics/06-recovery.md#spurious_retransmissions), [`retransmitted_share`](metrics/07-protocol-overhead.md#retransmitted_share) | Datagrams the packet filter duplicated (either direction) |
| `filter_delayed` | datagrams |  | Datagrams the packet filter delayed (either direction, copies included) |
| `peers_evicted` | events |  | Idle peers removed from the peer table (instance only) |
| `peers_restarted` | events |  | Times a peer was recognised as a new run (a greater incarnation): its old state was dropped |
| `stale_incarnation` | entries |  | Confirmations dropped because they come from an older run of the peer or answer an older run of this instance |
| `reordered_seen` | messages | [`datagrams_reordered`](metrics/05-reliability.md#datagrams_reordered) | New data messages that arrived with an id below the highest seen |
| `pending_transmissions` | messages | [`messages_given_up`](metrics/05-reliability.md#messages_given_up), [`queue_peak`](metrics/08-resources.md#queue_peak), [`stalls`](metrics/11-stability.md#stalls), [`pending_transmissions`](metrics/12-internal-state.md#pending_transmissions), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | Sent messages waiting for a received-confirmation |
| `pending_confirmations` | entries | [`pending_confirmations`](metrics/12-internal-state.md#pending_confirmations), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | Confirmation entries we owe the peer: not yet passed by its watermark, or delivered entries still repeated |
| `incomplete_messages` | messages | [`queue_peak`](metrics/08-resources.md#queue_peak), [`incomplete_messages`](metrics/12-internal-state.md#incomplete_messages), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | Messages being reassembled (received in part, not complete) |
| `reassembly_bytes` | bytes | [`reassembly_memory`](metrics/08-resources.md#reassembly_memory), [`reassembly_bytes`](metrics/12-internal-state.md#reassembly_bytes), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | Memory held by the messages being reassembled: message sizes and bitmaps |
| `delivery_queue_length` | messages | [`queue_peak`](metrics/08-resources.md#queue_peak), [`delivery_queue_length`](metrics/12-internal-state.md#delivery_queue_length), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | Received messages waiting for receive() |
| `ccmid` | message id | [`ccmid`](metrics/12-internal-state.md#ccmid), [`pccmid`](metrics/12-internal-state.md#pccmid) | Watermark we announce to the peer: every message id up to it is confirmed, given up or refused (complete_confirmed_msg_id) |
| `pccmid` | message id | [`pccmid`](metrics/12-internal-state.md#pccmid) | Watermark announced by the peer (peers_complete_confirmed_msg_id) |
| `path_mtu` | bytes |  | MTU in bytes of the route to the peer, as found at connect() or at the first datagram from it; 0 when not known |
| `mtu_refused` | flag |  | 1 while the peer is refused for data because the largest datagram does not fit the path to it, else 0 |
| `recvmmsg_calls` | calls | [`syscall_rate`](metrics/10-kernel.md#syscall_rate), [`batch_size`](metrics/10-kernel.md#batch_size) | recvmmsg() calls that returned datagrams |
| `recvmmsg_datagrams` | datagrams | [`syscall_rate`](metrics/10-kernel.md#syscall_rate), [`batch_size`](metrics/10-kernel.md#batch_size) | Datagrams returned by recvmmsg() |
| `sendmmsg_calls` | calls | [`syscall_rate`](metrics/10-kernel.md#syscall_rate), [`batch_size`](metrics/10-kernel.md#batch_size) | sendmmsg() calls that sent datagrams |
| `sendmmsg_datagrams` | datagrams | [`syscall_rate`](metrics/10-kernel.md#syscall_rate), [`batch_size`](metrics/10-kernel.md#batch_size) | Datagrams sent by sendmmsg() |
| `socket_receive_buffer` | bytes | [`socket_drops`](metrics/10-kernel.md#socket_drops), [`socket_buffer_size`](metrics/10-kernel.md#socket_buffer_size), [`socket_queues`](metrics/10-kernel.md#socket_queues) | Receive buffer size in bytes the kernel accepted for the socket (SO_RCVBUF read back; Linux caps the request at net.core.rmem_max) |
| `socket_send_buffer` | bytes | [`socket_buffer_size`](metrics/10-kernel.md#socket_buffer_size) | Send buffer size in bytes the kernel accepted for the socket (SO_SNDBUF read back; Linux caps the request at net.core.wmem_max) |
| `max_datagram_on_wire` | bytes |  | Largest datagram on the wire in bytes: IPv4 and UDP headers (28), the datagram header (20) and block_size; the MTU of every path must be at least this, IP never fragments |
| `interface_mtu` | bytes |  | MTU in bytes of the interface the instance is bound to; 0 when it is bound to all addresses or the MTU is not known |

## Collectors (`peers[].collectors`)

What `tools/collect` read of the process from outside (`/proc`, `ss`, `perf stat`) and of the host's counters over the run;
a key marked optional is absent when it has no value, and every figure may be unavailable (see above).

| Field | Type | Unit | Definition | Meaning |
| --- | --- | --- | --- | --- |
| `collectors_version` | integer | integer |  | version of the document layout |
| `process` | figure | section |  | CPU, memory, context switches and faults of the process, sampled from /proc/<pid> |
| `process.pid` | integer | integer |  | process id |
| `process.interval_s` | number | seconds |  | sampling interval |
| `process.samples` | integer | integer |  | samples taken |
| `process.observed_s` | number | seconds | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | time from attaching to the last sample |
| `process.cpu_user_s` | number | seconds | [`cpu_utilization_process`](metrics/08-resources.md#cpu_utilization_process) | user CPU time of the process at the last sample |
| `process.cpu_system_s` | number | seconds | [`cpu_utilization_process`](metrics/08-resources.md#cpu_utilization_process) | system CPU time of the process at the last sample |
| `process.cpu_s` | number | seconds |  | CPU time (user plus system) at the last sample |
| `process.threads` | list | list | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | every thread seen: name, tid, CPU, context switches, faults, first and last sample |
| `process.threads[].tid` | integer | integer |  | thread id |
| `process.threads[].name` | text | text |  | thread name (mdp-send, mdp-recv, peer-gen, peer-rx, peer-evt) |
| `process.threads[].cpu_s` | number | seconds |  | CPU time (user plus system) at the last sample |
| `process.threads[].user_s` | number | seconds |  | user CPU time of the thread |
| `process.threads[].system_s` | number | seconds |  | system CPU time of the thread |
| `process.threads[].voluntary_ctxt_switches` | integer | switches | [`context_switches`](metrics/10-kernel.md#context_switches) | the thread (or all threads) gave up the CPU |
| `process.threads[].involuntary_ctxt_switches` | integer | switches | [`context_switches`](metrics/10-kernel.md#context_switches) | the thread (or all threads) was preempted |
| `process.threads[].minor_faults` | integer | faults | [`context_switches`](metrics/10-kernel.md#context_switches) | page faults served without I/O |
| `process.threads[].major_faults` | integer | faults | [`context_switches`](metrics/10-kernel.md#context_switches) | page faults that needed I/O |
| `process.threads[].first_seen_s` | number | seconds |  | time of the first sample that saw the thread |
| `process.threads[].last_seen_s` | number | seconds |  | time of the last sample that saw the thread |
| `process.threads[].cpu_share` | number, optional | cores | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | cpu_s over observed_s: CPU seconds per second (a thread above 1 is impossible) |
| `process.cpu_by_thread_name_s` | map | seconds | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | CPU of the threads summed by thread name |
| `process.voluntary_ctxt_switches` | integer | switches | [`context_switches`](metrics/10-kernel.md#context_switches) | the thread (or all threads) gave up the CPU |
| `process.involuntary_ctxt_switches` | integer | switches | [`context_switches`](metrics/10-kernel.md#context_switches) | the thread (or all threads) was preempted |
| `process.minor_faults` | integer | faults | [`context_switches`](metrics/10-kernel.md#context_switches) | page faults served without I/O |
| `process.major_faults` | integer | faults | [`context_switches`](metrics/10-kernel.md#context_switches) | page faults that needed I/O |
| `process.series` | list | list | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | one row per sample: t_s, process cpu_s, rss_bytes and cpu_s of every thread by tid |
| `process.series[].t_s` | number | seconds |  | time of the sample from attaching |
| `process.series[].cpu_s` | number | seconds |  | CPU time (user plus system) at the last sample |
| `process.series[].rss_bytes` | integer or null | bytes | [`rss`](metrics/08-resources.md#rss), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | resident set size at the last sample |
| `process.series[].threads` | map | list | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | every thread seen: name, tid, CPU, context switches, faults, first and last sample |
| `process.cpu_share` | number, optional | cores | [`cpu_utilization_thread`](metrics/08-resources.md#cpu_utilization_thread) | cpu_s over observed_s: CPU seconds per second (a thread above 1 is impossible) |
| `process.rss_bytes` | integer, optional | bytes | [`rss`](metrics/08-resources.md#rss), [`bounded_memory`](metrics/13-verdicts.md#bounded_memory) | resident set size at the last sample |
| `process.rss_peak_bytes` | integer, optional | bytes | [`rss`](metrics/08-resources.md#rss) | highest resident set size (VmHWM) seen |
| `process.rss` | unavailable, optional | section |  | unavailable: the process has no memory lines in /proc/<pid>/status |
| `sockets` | figure | section or count |  | the UDP sockets of the process (queue peaks and drops) or their number in ss |
| `sockets.sockets` | list | section or count |  | the UDP sockets of the process (queue peaks and drops) or their number in ss |
| `sockets.sockets[].local_port` | integer | port |  | local port of the socket |
| `sockets.sockets[].rx_queue_peak` | integer | bytes | [`socket_queues`](metrics/10-kernel.md#socket_queues) | highest receive queue seen in /proc/net/udp |
| `sockets.sockets[].tx_queue_peak` | integer | bytes | [`socket_queues`](metrics/10-kernel.md#socket_queues) | highest send queue seen in /proc/net/udp |
| `sockets.sockets[].drops` | integer | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | datagrams the kernel dropped at the socket (/proc/net/udp drops column), summed over the sockets |
| `sockets.drops` | integer | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | datagrams the kernel dropped at the socket (/proc/net/udp drops column), summed over the sockets |
| `sockets.ss` | figure | section |  | queues from `ss -uamn` |
| `sockets.ss.recv_q_peak` | integer | bytes | [`socket_queues`](metrics/10-kernel.md#socket_queues) | highest Recv-Q seen by ss |
| `sockets.ss.send_q_peak` | integer | bytes | [`socket_queues`](metrics/10-kernel.md#socket_queues) | highest Send-Q seen by ss |
| `sockets.ss.sockets` | integer | section or count |  | the UDP sockets of the process (queue peaks and drops) or their number in ss |
| `kernel` | section | section |  | the change of the host's counters over the run (whole network namespace) |
| `kernel.udp` | figure | section |  | UDP counters of /proc/net/snmp (what nstat prints as Udp...) |
| `kernel.udp.in_datagrams` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpInDatagrams |
| `kernel.udp.no_ports` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpNoPorts |
| `kernel.udp.in_errors` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpInErrors |
| `kernel.udp.out_datagrams` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpOutDatagrams |
| `kernel.udp.rcvbuf_errors` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpRcvbufErrors |
| `kernel.udp.sndbuf_errors` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpSndbufErrors |
| `kernel.udp.in_csum_errors` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpInCsumErrors |
| `kernel.udp.mem_errors` | integer or unavailable | datagrams | [`socket_drops`](metrics/10-kernel.md#socket_drops) | UdpMemErrors |
| `kernel.ip` | figure | section |  | IP fragmentation and reassembly counters |
| `kernel.ip.frag_oks` | integer or unavailable | datagrams | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpFragOKs |
| `kernel.ip.frag_fails` | integer or unavailable | datagrams | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpFragFails |
| `kernel.ip.frag_creates` | integer or unavailable | fragments | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpFragCreates |
| `kernel.ip.reasm_timeout` | integer or unavailable | datagrams | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpReasmTimeout |
| `kernel.ip.reasm_reqds` | integer or unavailable | fragments | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpReasmReqds |
| `kernel.ip.reasm_oks` | integer or unavailable | datagrams | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpReasmOKs |
| `kernel.ip.reasm_fails` | integer or unavailable | datagrams | [`ip_fragmentation`](metrics/10-kernel.md#ip_fragmentation) | IpReasmFails |
| `kernel.softirq` | figure | section |  | softirq counts over the run |
| `kernel.softirq.net_rx` | integer | softirqs | [`softirq_share`](metrics/10-kernel.md#softirq_share) | NET_RX softirqs of all CPUs |
| `kernel.softirq.net_tx` | integer | softirqs | [`softirq_share`](metrics/10-kernel.md#softirq_share) | NET_TX softirqs of all CPUs |
| `kernel.softirq.total` | integer | softirqs | [`softirq_share`](metrics/10-kernel.md#softirq_share) | softirqs of every kind |
| `kernel.softirq.net_rx_share` | number or unavailable | ratio | [`softirq_share`](metrics/10-kernel.md#softirq_share) | net_rx over total |
| `kernel.softirq.net_tx_share` | number, optional | ratio | [`softirq_share`](metrics/10-kernel.md#softirq_share) | net_tx over total |
| `perf` | figure | section |  | cycles, instructions and cache misses of the process from perf stat |
| `perf.scope` | text | text |  | user (counted at user level) or user+kernel |
| `perf.basis` | text | text |  | what the figure is taken over |
| `perf.note` | text, optional | text |  | a caveat of the figure |
| `perf.owner_command` | text, optional | text | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | the command the owner may run to make it available; the collectors never run it |
| `perf.cycles` | figure | cycles | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | processor cycles of the process from attach to exit |
| `perf.cycles.value` | integer | count |  | the counter, summed over core types |
| `perf.cycles.running_percent` | number | percent |  | share of the process's time the counter was counting; the smallest over the core types. A CPU with two core types lists each event once per type, each line with the share of the time the process ran on that type (`perf stat -x, -e cycles:u -- COMMAND`, field 5 of each line; the shares of the types add up to about 100), so a value below 100 there is the share on the less used type, not multiplexing; on a CPU with one core type it is multiplexing |
| `perf.instructions` | figure | instructions | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | retired instructions of the process from attach to exit |
| `perf.instructions.value` | integer | count |  | the counter, summed over core types |
| `perf.instructions.running_percent` | number | percent |  | share of the process's time the counter was counting; the smallest over the core types. A CPU with two core types lists each event once per type, each line with the share of the time the process ran on that type (`perf stat -x, -e cycles:u -- COMMAND`, field 5 of each line; the shares of the types add up to about 100), so a value below 100 there is the share on the less used type, not multiplexing; on a CPU with one core type it is multiplexing |
| `perf.cache_misses` | figure | misses | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | cache misses of the process from attach to exit |
| `perf.cache_misses.value` | integer | count |  | the counter, summed over core types |
| `perf.cache_misses.running_percent` | number | percent |  | share of the process's time the counter was counting; the smallest over the core types. A CPU with two core types lists each event once per type, each line with the share of the time the process ran on that type (`perf stat -x, -e cycles:u -- COMMAND`, field 5 of each line; the shares of the types add up to about 100), so a value below 100 there is the share on the less used type, not multiplexing; on a CPU with one core type it is multiplexing |
| `allocations` | figure | section or count | [`allocations`](metrics/08-resources.md#allocations) | operator new calls of the process (count_allocs build, preloaded counter) |
| `allocations.allocations` | integer | section or count | [`allocations`](metrics/08-resources.md#allocations) | operator new calls of the process (count_allocs build, preloaded counter) |
| `allocations.allocated_bytes` | integer | bytes | [`allocations`](metrics/08-resources.md#allocations) | bytes requested by those calls |
| `allocations.deallocations` | integer | count | [`allocations`](metrics/08-resources.md#allocations) | operator delete calls |
| `allocations.allocations_per_message` | number, optional | allocations | [`allocations`](metrics/08-resources.md#allocations) | allocations over messages |
| `allocations.allocated_bytes_per_message` | number, optional | bytes | [`allocations`](metrics/08-resources.md#allocations) | allocated bytes over messages |
| `allocations.messages` | integer, optional | messages |  | messages the figure is divided by |
| `allocations.basis` | text, optional | text |  | what the figure is taken over |
| `stability` | figure | section |  | variance of the rate and stalls, from the CSV time series |
| `stability.intervals` | integer | integer | [`throughput_variance`](metrics/11-stability.md#throughput_variance) | sampling intervals of the series |
| `stability.tx_packets_cv` | number or unavailable | ratio | [`throughput_variance`](metrics/11-stability.md#throughput_variance) | coefficient of variation of the datagrams sent per interval |
| `stability.rx_packets_cv` | number or unavailable | ratio | [`throughput_variance`](metrics/11-stability.md#throughput_variance) | coefficient of variation of the datagrams received per interval |
| `stability.messages_delivered_cv` | number or unavailable | ratio | [`throughput_variance`](metrics/11-stability.md#throughput_variance) | coefficient of variation of the messages delivered per interval |
| `stability.stall_intervals` | integer | intervals | [`stalls`](metrics/11-stability.md#stalls) | intervals with no datagram sent or received while transmissions were pending |
| `stability.longest_stall_ms` | number | milliseconds | [`stalls`](metrics/11-stability.md#stalls) | the longest run of consecutive stalled intervals |
| `derived` | figure | section |  | figures computed from the above and the peer's summary |
| `derived.messages` | integer | messages |  | messages the figure is divided by |
| `derived.payload_bytes` | integer | bytes |  | payload bytes sent plus received (the peer's own definition) |
| `derived.messages_per_cpu_s` | number or unavailable | messages per CPU second | [`messages_per_s_per_core`](metrics/09-cpu-efficiency.md#messages_per_s_per_core) | messages per second per core used: the inverse of CPU per message |
| `derived.cpu_window_basis` | text, optional | text |  | how the peer's window ends |
| `derived.sendmmsg_datagrams_per_call` | number or unavailable | datagrams |  | mean datagrams per sendmmsg call |
| `derived.recvmmsg_datagrams_per_call` | number or unavailable | datagrams |  | mean datagrams per recvmmsg call |
| `derived.counter_scope` | text, optional | text | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | user or user+kernel: what the hardware counters count |
| `derived.cycles_per_message` | number or unavailable | cycles | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | cycles over messages sent plus received |
| `derived.cycles_per_payload_byte` | number or unavailable | cycles | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | cycles over payload bytes sent plus received |
| `derived.instructions_per_message` | number or unavailable | instructions | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | instructions over messages sent plus received |
| `derived.instructions_per_cycle` | number or unavailable | ratio | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | instructions over cycles |

## Fingerprint (`fingerprint`)

What the run ran on, read from the host and never changed; names that identify the host or its user are not recorded.

| Field | Type | Unit | Definition | Meaning |
| --- | --- | --- | --- | --- |
| `fingerprint_version` | integer | integer |  | version of the document layout |
| `kernel` | section | section |  | the running kernel |
| `kernel.release` | text | text |  | kernel release (uname -r) |
| `kernel.version` | text | text |  | kernel version string |
| `kernel.machine` | text | text |  | machine architecture |
| `cpu` | figure | section |  | processor model and frequency settings |
| `cpu.model` | text or unavailable | text |  | processor model name |
| `cpu.logical_cpus` | integer | cpus |  | logical processors |
| `cpu.smt_active` | boolean or unavailable | boolean |  | simultaneous multithreading is on |
| `cpu.hybrid_core_types` | map or value | text per core type |  | the processors of each core type of a hybrid processor, as a range; `none` for a processor with one type |
| `cpu.governor` | map or unavailable | processors per governor |  | how many processors use each cpufreq governor |
| `cpu.scaling_driver` | text or unavailable | text |  | cpufreq driver of the first processor |
| `cpu.turbo_enabled` | boolean or unavailable | boolean |  | turbo (boost) frequencies are allowed |
| `cpu.memory_total_bytes` | integer or unavailable | bytes |  | installed memory (MemTotal) |
| `power` | figure | section |  | power source and platform profile |
| `power.ac_online` | boolean or unavailable | boolean |  | the mains adapter is connected |
| `power.platform_profile` | text or unavailable | text |  | ACPI platform profile (performance, balanced, low-power ...) |
| `sysctl` | figure | section |  | kernel settings that matter to UDP and to perf |
| `sysctl.perf_event_paranoid` | integer or unavailable | integer | [`cycles_per_message`](metrics/09-cpu-efficiency.md#cycles_per_message) | kernel.perf_event_paranoid |
| `sysctl.rmem_max` | integer or unavailable | bytes |  | net.core.rmem_max: the largest receive buffer a socket may ask for |
| `sysctl.wmem_max` | integer or unavailable | bytes |  | net.core.wmem_max: the largest send buffer a socket may ask for |
| `sysctl.rmem_default` | integer or unavailable | bytes |  | net.core.rmem_default |
| `sysctl.wmem_default` | integer or unavailable | bytes |  | net.core.wmem_default |
| `sysctl.netdev_max_backlog` | integer or unavailable | datagrams |  | net.core.netdev_max_backlog: the input queue of a processor |
| `interfaces` | map | section |  | one entry per interface the run used, by name |
| `interfaces.<name>.mtu` | integer or unavailable | bytes |  | interface MTU |
| `interfaces.<name>.tx_queue_len` | integer or unavailable | datagrams |  | transmit queue length of the interface |
| `interfaces.<name>.qdisc` | text or unavailable | text |  | queueing discipline of the interface |
| `interfaces.<name>.offloads` | map or unavailable | text per flag |  | state (on, off) of the offload flags that change what the kernel does per datagram |
| `interfaces.<name>.driver` | text or unavailable | text |  | network driver |
| `build` | figure | section |  | how the library and mdp_peer were built |
| `build.directory` | text | text |  | build directory (the user's home and the repository are shortened) |
| `build.options` | map | section |  | meson options that change the code (build type, optimisation, sanitizers, tracing, allocation counting) |
| `build.library_compile` | unavailable or section | section |  | compiler and flags of the library's main source file |
| `build.library_compile.compiler` | text | text |  | compiler command |
| `build.library_compile.flags` | list | text |  | compiler flags that change the code |
| `build.library_compile.compiler_version` | text or unavailable | text |  | first line of the compiler's --version |
| `git` | figure | section |  | source revision |
| `git.commit` | text | text |  | git commit of the tree |
| `git.dirty` | boolean or unavailable | boolean |  | tracked files differ from the commit |
| `tools` | map, optional | section |  | versions of the external programs the run used, by program name (iperf), as the program reports them; absent when it used none |
| `python` | text | text |  | version of the python that recorded the run |
| `label` | text | text |  | what the numbers are worth on this host: `orientation only: ...` unless on mains power in the performance profile |

## Benchmark section (`bench`)

What the benchmark runner (`tools/bench/run.py`) knew about the run besides what it measured; absent from a run taken by hand.
A run is a result only when `orientation_only` is false and `eligible` is true; a run taken with the `--quick` override
(`quick` is not null) is never a result.

| Field | Type | Unit | Definition | Meaning |
| --- | --- | --- | --- | --- |
| `run_id` | text | text |  | name of the run's folder: the variant, the varied value and the repeat, and a hash of the sweep, variant, value, repeat, commit (with a hash of the uncommitted changes of a dirty tree), the quick override and the tag |
| `sweep` | text | text |  | name of the sweep file |
| `class` | text | text |  | class of the sweep: reqresp, iops or bulk |
| `variant` | text | text |  | the program under measurement: unoptimized, optimized, original, tcp_framed, udp_mmsg, udp_raw, iperf_tcp or iperf_udp |
| `parameter` | text | text |  | the one parameter the sweep varies |
| `value` | any | value |  | its value at this run |
| `repeat` | integer | number |  | repeat number of this run within the sweep, from 1 |
| `seed` | integer | number |  | seed given to the peers: the repeat number |
| `labels` | list | text |  | what every result of this run is labelled with (the sweep's labels, the variant's, the environment's) |
| `duration_s` | number | seconds |  | duration the peers were asked to generate for, the quick override applied |
| `warmup_s` | number | seconds |  | warm-up the peers leave out of their rates, the quick override applied |
| `quick` | null or section | section |  | null, or the short form the sweep was run in (`--quick`): the duration, warm-up and repeats it was shortened to; such a run is never a result |
| `quick.duration_s` | number | seconds |  | duration the peers were asked to generate for, the quick override applied |
| `quick.warmup_s` | number | seconds |  | warm-up the peers leave out of their rates, the quick override applied |
| `quick.repeats` | integer | number |  | repeats of the sweep after the override |
| `cpu_budget` | integer | cpus |  | the CPUs the processes of the run share: the same for every variant of a point |
| `cpus` | text | text |  | the CPU list every process was pinned to with taskset |
| `placement` | map | text per process |  | the `Cpus_allowed_list` of each process read from /proc after it started |
| `orientation_only` | boolean | boolean |  | the host was not on mains power in the performance profile with the performance governor: the numbers are orientation only |
| `orientation_reasons` | list | text |  | why the run is orientation only (empty when it is not) |
| `flags` | list | section |  | everything that makes the run less than a result: verdict failed, collector missing, power state, dirty tree, build type, environment, noisy neighbour, placement |
| `flags[].flag` | text | text |  | name of the flag |
| `flags[].category` | text | text |  | the eligibility class the flag belongs to: verdicts, collectors, governor, environment or clean_tree |
| `flags[].detail` | text | text |  | what was seen |
| `eligible` | boolean | boolean |  | no flag of a class the sweep requires (its `eligibility.require`) is set |
| `environment_checks` | list | section |  | the `check` commands of tools/env that held before the run started (a run whose check did not hold is refused) |
| `environment_checks[].command` | text | text |  | the check command as it was run |
| `environment_checks[].status` | text | text |  | held, differs or unavailable |
| `environment_checks[].exit_code` | integer | status |  | exit status of the check |
| `load_average` | list | load |  | the 1, 5 and 15 minute load averages when the run started (information; the noisy-neighbour flag rests on the busy share of the run's CPUs) |
| `busy_share_of_cpus` | number or unavailable | ratio |  | share of the run's CPUs that other work used in the half second before the run started |
| `reference_messages_per_s` | number, optional | messages per second |  | the closed-loop maximum of the same point and variant that an offered load is a percentage of |
| `drivers` | list | text |  | what the run's drivers did: a restart, an outage |
