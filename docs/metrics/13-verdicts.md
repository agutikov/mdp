# Run verdicts

Whether the numbers of a run may be believed: seven verdicts, each a pass, a fail, unavailable or not applicable, written at the end of every `mdp_peer` run.

A rate is called goodput only when the receiving application got the messages, intact, once each, and the run drained to its end. The verdicts are how a run proves that. Every one is a function of a record of the run, the *evidence* (counts, gauges, a series of samples), and of nothing else: one function, `evaluate()` in `src/peer/verdicts.cc`, holds every rule. The exit status of `mdp_peer`, the `failure` text and the label of the rates in its summary are derived from its answer, and `mdp_peer --evaluate FILE` runs it again on the evidence stored in a verdict document, so a checker after the run (`tools/verify_run.py`) cannot disagree with the peer. The fields are in [verdict-fields.md](verdict-fields.md) and [verdict-schema.json](../verdict-schema.json), versioned by `verdict_schema`.

A verdict is `pass`, `fail`, `unavailable` (it could not be judged: nothing is claimed, never a pass by default) or `not_applicable` (this peer has no such role: a pure sender receives no load, a receiver that waits for nobody has no end to reach). A run is **eligible** for goodput claims when no verdict failed and `integrity`, `unique_delivery`, `loss_accounting`, `eventual_completion` and `no_library_failure` are `pass` or `not_applicable`; `bounded_memory` and `clock_sane` may be unavailable. The exit status is 1 exactly when a verdict failed. A run is judged by both its ends: a verdict fails for the run if it failed at either peer, and the run is eligible when both peers are and each of the five verdicts above is a `pass` at some peer (a sender alone received nothing, so nothing verified its messages: it makes no claim; the messages it sent must also equal what the receiver verified and misses). `tools/verify_run.py` puts the documents of the peers together.

No verdict reads the speed of the machine. They are built from counts, sets and a series sampled by progress (one sample per 1024 load messages sent plus received, and at the latest every 50 ms), and the growth fit of the memory is against that progress, never against time; the same run slowed down or sped up gives the same verdicts (`verdict_rules` and `verdict_fixtures` stretch the timestamps of constructed and of recorded series).

### `integrity`

Every message the application received is what a peer sent: magic, size, the payload checksum and the fill pattern, which is a function of source, sequence number and kind. $\text{rx\_mismatches} = 0$. `fail` on any message that failed verification, `unavailable` when `--no-verify` was given, `not_applicable` for a peer that receives no load. A message damaged on the way is counted here and, as a stand-in for the message that never arrived intact, as missing in `unique_delivery`. Held to the oracle (`tests/oracle/oracle.h`: sets and hashes of what was sent and what the application got) on seeded streams with drops, duplicates and corrupted copies.

- **Unit:** verdict (pass, fail, unavailable, not_applicable)
- **Measured:** peer (the receiver)
- **Names:** `verify`, `receives_load`, `rx_mismatches`, `rx_verified`
- **Status:** available
- **Cost:** the checksum and fill check of every received message, which `--no-verify` turns off
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`

### `unique_delivery`

Every message of every source was delivered once and none is missing: the receiver keeps, per source and kind, a sequence bitmap (everything below `next` seen, the set of those above it) and the end marker's count. $\text{rx\_duplicates} = 0$ and $\text{rx\_missing} = 0$, where a missing message is a sequence number up to the announced end (or, without an end marker, up to the highest seen) that never arrived intact. `unavailable` without verification (the sequences are not tracked), `not_applicable` without load.

- **Unit:** verdict
- **Measured:** peer (the receiver)
- **Names:** `verify`, `receives_load`, `rx_duplicates`, `rx_missing`, `rx_verified`
- **Status:** available
- **Cost:** a set of sequence numbers per source, bounded by the messages in flight
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`

### `loss_accounting`

Every message is accounted for, at both ends of one peer. What was sent ends as confirmed, timed out, ended by a restart of the peer, or is outstanding: $\text{app\_sent} = \text{app\_confirmed} + \text{app\_timed\_out} + \text{app\_restarted} + \text{outstanding\_at\_stop}$, and after the drain nothing is outstanding and nothing was given up with an unknown outcome. What was received is the sum of its parts: $\text{rx\_messages} = \text{rx\_verified} + \text{rx\_mismatches} + \text{rx\_duplicates} + \text{rx\_control}$. The application's counts equal the library's (`messages_confirmed_received`, `messages_timed_out`, `messages_peer_restarted` when nothing is outstanding, `messages_delivered` always), and a requester never got more responses than it sent requests. Any broken identity fails it, and each failure says which.

- **Unit:** verdict
- **Measured:** peer, against the library's counters at the end
- **Names:** `app_sent`, `app_confirmed`, `app_timed_out`, `app_restarted`, `outstanding_at_stop`, `rx_messages`, `rx_verified`, `rx_mismatches`, `rx_duplicates`, `rx_control`, `requests_sent`, `responses_received`, `lib_messages_delivered`, `lib_confirmed_received`, `lib_timed_out`, `lib_peer_restarted`, `messages_delivered`, `messages_confirmed_received`, `messages_timed_out`, `messages_peer_restarted`
- **Status:** available
- **Cost:** a counter per outcome in the peer
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`

### `bounded_memory`

Resident memory and the library's queues stay bounded over the whole series, and what the queues do not explain does not grow. Hard limits, on every sample: $\text{delivery\_queue\_length} \le \text{max\_rx\_queue}$, $\text{reassembly\_bytes} \le$ the reassembly limit in effect (`max_reassembly_bytes`, or its default), $\text{incomplete\_messages} \le \text{max\_incomplete\_messages}$, $\text{pending\_transmissions} \le \text{max\_enqueued\_messages} \times \text{peers}$, and the resident memory $\le$ `rss_limit_bytes` (`--rss-limit`) or, by default, the first sample plus the slack plus the reassembly limit plus $(\text{max\_rx\_queue} + \text{max\_enqueued\_messages} \times \text{peers}) \times (\text{message\_bytes\_max} + 256)$ plus the memory of the confirmation entries, below.

Confirmation entries: for every message it receives the library keeps an entry until the sender's watermark passes it, and for every message the application took one that is repeated `delivered_repeats` times with a back-off ($100\,\text{ms} \times (2 + 4 + 8 + 16 + 32)$ at the default configuration). The number of entries therefore follows the rate of the sender, not a configured count, and their gauge is `pending_confirmations`. An entry is two nodes of the receiver window, 56 bytes each, which the allocator rounds to 64: $\text{confirmation\_entry\_bytes} = 128$ (`confirmation_cost` holds the number to the structure of the window). The allocator keeps the memory of the entries that went, so what the entries explain at a sample is the high-water mark of the gauge up to it, $h_i = 128 \times \max_{j \le i} \text{pending\_confirmations}_j$. The hard bound is judged on $\text{rss\_bytes}_i - \min(\text{rss\_bytes}_i, h_i)$; an explicit `--rss-limit` is a limit on the resident memory itself.

Growth: over the samples of the last third of the progress ($p \ge p_{min} + \tfrac{2}{3}(p_{max} - p_{min})$) the resident memory less what the gauges explain, $m_i = \text{rss\_bytes}_i - \max_{j \le i} E_j$ with $E_j = (\text{delivery\_queue\_length}_j + \text{pending\_transmissions}_j)(\text{message\_bytes\_mean} + 256) + \text{reassembly\_bytes}_j + 128 \times \text{pending\_confirmations}_j$, is fitted by least squares against $p_i$; the growth is the slope times the progress covered by the third, and the verdict fails when it exceeds `rss_slack_bytes` (`--rss-slack`, default 16 MiB plus four of the largest messages). The explained memory is the high-water mark of the gauges' memory, not its present value, because the allocator keeps what the library freed: a queue that drains does not give its memory back to the system. A leak shows as a slope; the start-up of the allocator and a queue that fills (explained by its gauge) or drains do not. A run with fewer than 9 samples or fewer than 1024 messages of progress, with no progress over the last third, or whose memory cannot be read is `unavailable` for the growth (a broken hard limit still fails). The fit is against progress, not time, so the verdict does not depend on how fast the run was.

- **Unit:** verdict
- **Measured:** peer (resident memory from `/proc/self/statm`, gauges from the library, at every sample of the series)
- **Names:** `rss_bytes`, `progress`, `delivery_queue_length`, `reassembly_bytes`, `incomplete_messages`, `pending_transmissions`, `pending_confirmations`, `peers`, `rss_available`, `rss_slack_bytes`, `rss_limit_bytes`, `message_bytes_mean`, `message_bytes_max`, `limit_rx_queue`, `limit_reassembly_bytes`, `limit_incomplete_messages`, `limit_enqueued_messages`, `max_rx_queue`, `max_reassembly_bytes`, `max_incomplete_messages`, `max_enqueued_messages`
- **Status:** available
- **Cost:** one read of `/proc/self/statm` and one statistics snapshot per 1024 messages, at most 4096 samples kept (the series is thinned by half and the stride doubled when full)
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`, `confirmation_cost`

### `eventual_completion`

The run reached its end: the drain completed (nothing pending, no response owed, every expected source announced its end and everything it announced arrived), the library reported quiet when stopped, and at the end of the drain the gauges `pending_transmissions`, `incomplete_messages`, `reassembly_bytes` and `delivery_queue_length` are zero. `not_applicable` for a peer that sends nothing and waits for no source (`--expect-sources 0`): it has no end to reach, and a claim from it cannot say that nothing was lost after the last message it saw.

- **Unit:** verdict
- **Measured:** peer, with the library's gauges at the end of the drain
- **Names:** `completion_defined`, `expect_sources`, `expected_sources_met`, `drain_completed`, `library_quiet`, `drain_pending_transmissions`, `drain_incomplete_messages`, `drain_reassembly_bytes`, `drain_delivery_queue_length`
- **Status:** available
- **Cost:** none beyond one statistics snapshot at the end of the drain
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`

### `no_library_failure`

The library did not stop with an error (`on_error`), no `send()` failed for a reason other than a full queue, and it reported no misuse of its own windows (`window_anomalies` is 0: it says nothing it claims can be trusted after that). $\text{library\_failed} = \text{false}$, $\text{library\_errors} = \varnothing$, $\text{lib\_window\_anomalies} = 0$.

- **Unit:** verdict
- **Measured:** peer, with the library's `window_anomalies`
- **Names:** `library_failed`, `library_errors`, `lib_window_anomalies`, `window_anomalies`
- **Status:** available
- **Cost:** none
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`

### `clock_sane`

The clocks did not step or run backwards during the run. Between two consecutive samples of the series, with $\Delta m$ the step of the monotonic clock (`mono_ns`) and $\Delta r$ that of the real-time clock (`real_ns`, read between two reads of itself and re-read when the pair was slow, so that a preemption is not mistaken for a step): $\Delta m \ge 0$ and $|\Delta r - \Delta m| \le \text{clock\_step\_limit\_ns} + \Delta m / 1000$, with the limit 50 ms by default (`--clock-step-limit`) and 0.1 % of the interval allowed for the slewing of a disciplined clock. `unavailable` with fewer than 2 samples.

- **Unit:** verdict
- **Measured:** peer (both clocks, at every sample of the series)
- **Names:** `mono_ns`, `real_ns`, `clock_step_limit_ns`
- **Status:** available
- **Cost:** three clock reads per sample
- **Check:** `verdict_rules`, `verdict_fixtures`, `verdict_mutations`, `verdicts_consistent`
