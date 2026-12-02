# P1 report — what exists, what changed, what it does

Closes phase P1 (refactor, missing functionality, instrumentation). Written at
the end of P1-S9. Every output below was produced by the command above it, on
the committed tree, built in a clean worktree (`git worktree add build/s9-gate HEAD`,
`meson setup build -Dwarning_level=3`, Meson's default `buildtype=debug`,
default configuration of that commit, `checksum=crc32`). Host: i9-14900HX,
governor `powersave`, `lo` without netem (`tc qdisc show dev lo` reads
`noqueue`), unpinned unless stated. Rates here are **single runs for
illustration, not measurements**; the baseline is P4's job. A number is
**goodput** only where the line says so (receiver, verified, drained, Q-003).

## 1. What exists now

| Component | Where | What it is |
| --- | --- | --- |
| Library | `src/mdp/`, `include/mdp/` | one `mdp::context` per instance: UDP socket, one receiver thread (`recvmmsg`), one sender thread (`sendmmsg`), peer table, counters; no mutable global state (`tools/check_no_globals.sh`); IPv4 only |
| Wire | `src/mdp/wire.cc`, `docs/protocol.md` | 20-byte header in network order, CRC-32 (`checksum=crc32\|off`), validation of every datagram, blocks for large messages, confirmation entries `0x40` received, `0x08` delivered, `0x20` blocks |
| State machines | `src/mdp/sender_window.cc`, `receiver_window.cc` | pure classes with injected time: retransmission with back-off, watermark, duplicate suppression, delivered confirmation, per-block selective retransmission, bounded reassembly; checked by `tests/test_windows.cc`, `test_properties.cc`, `test_blocks.cc` against the oracle `tests/oracle/` |
| API | `docs/api.md`, `docs/config-keys.md` | `connect/disconnect/blacklist/peers`, `send/send_batch`, `receive`, `poll_events`, `message_state`, `stats_snapshot`, `stop(timeout)` drains; config as struct, string or dictionary; packet filter hook (`mdp/filter.h`) |
| Statistics, logging | `docs/statistics.md`, `docs/stats-schema.json` | counters and gauges per instance and per peer, JSON and CSV, generated schema; spdlog with a named logger per instance |
| Buffers | `include/mdp/buffer.h` | raw bytes are `mdp::buffer` and spans, no byte vectors (`tools/check_no_byte_vectors.sh`) |
| `mdp_peer` | `src/peer/`, `docs/peer.md` | load generator, receiver and verifier on the public API: destinations with weights, size mixes, open and closed loop, `iops` and `bulk` profiles, uni/bi/reqresp, verification, drain, JSON/CSV summary with generated schema, CPU pinning |
| Examples | `examples/` | echo server and client on the public headers only |
| Gate | `run_tests.sh` | build, lints, format, tests, ASan/UBSan, TSan, trace build, shim and invariance checks, release voice, generators, gate honesty; `meson test -C build --suite heavy` is the long sweep |

Limits (defaults are in the generated `docs/config-keys.md`; the values below
are read from it by `grep -E '^\| `(max_|reassembly|packet_retr)' docs/config-keys.md`):
messages up to `max_message_size` (16 MiB default, configurable below 4 GiB),
blocks of `max_packet_size - 20` bytes, `max_enqueued_messages`,
`max_enqueued_packets`, `max_rx_queue`, `max_incomplete_messages`,
`max_reassembly_bytes`, `reassembly_timeout`. State is bounded by these; the
sender's memory is bounded by message count, not bytes (limitation below).

## 2. Wire changes made in P1

Allowed by Q-001, each for unfinished functionality or a finding; unchanged:
header size and field order, flag bits, confirmation layout (watermark word,
then entries), ids. No version or magic field was added.

| Change | Finding | Where |
| --- | --- | --- |
| Header and confirmation words in network byte order (were host order) | F-009 | `src/mdp/wire.cc` |
| `crc32` field is a CRC-32 of header bytes 0-15 and the payload, checked on receipt (was the constant `0xCCCCCCCC`, unchecked); `checksum = crc32\|off` | F-009 | `src/mdp/wire.cc`, `config::checksum` |
| Every datagram validated against its length, flags, ids; malformed ones dropped and counted by reason | F-005 | `wire::parse` |
| Zero-size data message is not part of the protocol (dropped, unconfirmed) | F-011 | `wire::parse` |
| Id 0 and ids above 2^53 not accepted | F-009 | `wire::parse` |
| Entry word type `0x08` (delivered to the application) next to `0x40` (received) | O-003 | `wire::entry_delivered` |
| Messages larger than one datagram: flag `MULTIPART` (`0x20`) with the block sequence number; `msg_size` is the size of the whole message; every block carries exactly `max_packet_size - 20` payload bytes (last zero padded); no new field | F-004 | `src/mdp/wire.cc`, `src/mdp/blocks.h` |
| Entry type `0x20` (blocks): id, `first_block(32) \| count(32)`, bitmap words, in windows; a complete message is confirmed by the plain `0x40` entry | F-004 | `wire::parse_entry`, `wire::append_blocks_entry` |

Source: `plans/m0-poc/p1-refactor/wire-changes.md`. The P1a phase may change
the size model and the checksum (ledger O-021, O-022).

## 3. Real examples

All commands run from the repository root with
`PEER=build/s9-gate/build/src/peer/mdp_peer`. `tools/report_pair.sh` starts a
receiver and a sender on loopback and prints their summaries; it echoes the
two `mdp_peer` command lines it runs (first lines of each output). The
sender's summary says `wire rate`: it counts what the peer confirmed and
verifies nothing itself. The receiver's says `goodput`: verified, delivered
once, run drained. `received 20001 verified 20000` counts the end-of-stream marker.

### (a) 1:1 unidirectional, 20000 messages of 1 KiB, verification on

At 0 % loss:

`tools/report_pair.sh --expect-sources 1 -- --count 20000 --size 1KiB`

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --expect-sources 1
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --count 20000 --size 1KiB
sender exit status 0
receiver exit status 0
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 25040.6 msg/s (wire rate, counted from tx_confirmed)
  also:    25040.6 msg/s, 0.0256416 GB/s, 0.205133 Gbit/s over 0.799 s
  sent 20000 (confirmed 20000, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 25169.3 msg/s (goodput, counted from rx_verified)
  also:    25169.3 msg/s, 0.0257734 GB/s, 0.206187 Gbit/s over 0.795 s
  sent 0 (confirmed 0, timed out 0)  received 20001 verified 20000  mismatches 0 duplicates 0 missing 0
```

With 10 % of the datagrams dropped by each side's seeded filter (the receiver
drops confirmations too):

`tools/report_pair.sh --expect-sources 1 --drop-rate 0.10 --seed 7 -- --count 20000 --size 1KiB --drop-rate 0.10 --seed 3`

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --expect-sources 1 --drop-rate 0.10 --seed 7
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --count 20000 --size 1KiB --drop-rate 0.10 --seed 3
sender exit status 0
receiver exit status 0
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 6333.55 msg/s (wire rate, counted from tx_confirmed)
  also:    6333.55 msg/s, 0.00648556 GB/s, 0.0518844 Gbit/s over 3.158 s
  sent 20000 (confirmed 20000, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 6342.61 msg/s (goodput, counted from rx_verified)
  also:    6342.61 msg/s, 0.00649483 GB/s, 0.0519586 Gbit/s over 3.153 s
  sent 0 (confirmed 0, timed out 0)  received 20001 verified 20000  mismatches 0 duplicates 0 missing 0
```

Every message arrives exactly once (verified 20000, no duplicates, missing or
mismatches), at a quarter of the rate: retransmission timeouts, not bandwidth.
Exit status 0 on both sides is the verdict.

### (b) The same scenario through the original build

`tools/report_original_contrast.sh` (builds the tag `mdp-original` through
`tools/build_original.sh`; the original has no `--count`, no verification, no
drop option, so loss is made by `tools/udp_shim.py` between sender and
receiver and the senders run for 4 s). The lines are the originals' own
state lines (cumulative counts; X and Y are sampled a moment apart, so they
are not equal; in the second case the Python forwarder, not the original, limits what reaches Y):

```
== no loss
+ mdp_peer 127.0.0.1 19100                     (receiver Y)
+ mdp_peer 127.0.0.1 19101 127.0.0.1 19100     (sender X), 4 s
X: send: 0.681258M pps 678.275MiB/s,  1366803   1.329GiB;  rcvd: 0.021486M pps   5.776MiB/s,    38284   0.011GiB;  data: 0.000000M pps   0.000MiB/s,        0   0.000GiB
Y: send: 0.015273M pps   5.623MiB/s,    44363   0.014GiB;  rcvd: 0.685811M pps 682.808MiB/s,  1706616   1.659GiB;  data: 0.685799M pps 669.726MiB/s,  1706592   1.628GiB
== 10 % drop X -> Y in tools/udp_shim.py
+ tools/udp_shim.py --listen 127.0.0.1:19111 --target 127.0.0.1:19110 --drop-fwd 0.1 --seed 7 --duration 4.5 --summary shim.json
X: send: 0.784746M pps 781.312MiB/s,  1555731   1.513GiB;  rcvd: 0.002839M pps   0.995MiB/s,     5567   0.002GiB;  data: 0.000000M pps   0.000MiB/s,        0   0.000GiB
Y: send: 0.006434M pps   2.761MiB/s,    16194   0.006GiB;  rcvd: 0.249380M pps 248.287MiB/s,   620649   0.603GiB;  data: 0.249374M pps 243.529MiB/s,   620637   0.592GiB
shim: {"dropped_fwd": 110354, "dropped_rev": 0, "rx_fwd": 1105597, "rx_rev": 11253, "sent_fwd": 995243, "sent_rev": 11253, "stray": 0, "stripped_entries": 0}
```

What it can tell: how many datagrams each side sent and read per second (about
0.68 M datagrams/s of 1 KiB, **packets/s on the wire, not goodput**). What it cannot tell: whether any message
arrived (the shim's own counters show 110354 dropped; neither peer's lines
differ in kind from the loss-free run), whether anything arrived twice, whether
the payload is intact, whether the receiver's application ever saw a message (it
does not: F-003), or that a lost message is never sent again (F-002). Its
sender at 10 % loss prints a rate as high as without loss. That is the case for
Q-003.

### (c) A fragmented message with loss (bulk profile, 4 MiB messages, 5 % drop)

`tools/report_pair.sh --profile bulk --expect-sources 1 --drop-rate 0.05 --seed 7 --json R.json -- --profile bulk --size 4MiB --count 8 --drop-rate 0.05 --seed 3 --json S.json`

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --profile bulk --expect-sources 1 --drop-rate 0.05 --seed 7 --json /tmp/cr.json
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --profile bulk --size 4MiB --count 8 --drop-rate 0.05 --seed 3 --json /tmp/c.json
sender exit status 0
receiver exit status 0
--- sender
summary: profile bulk, pattern uni, closed_loop, drain completed
  primary: payload_gbytes_per_s = 0.0156701 GB/s (wire rate, counted from tx_confirmed)
  also:    3.73605 msg/s, 0.0156701 GB/s, 0.125361 Gbit/s over 2.141 s
  sent 8 (confirmed 8, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile bulk, pattern uni, receive_only, drain completed
  primary: payload_gbytes_per_s = 0.0233029 GB/s (goodput, counted from rx_verified)
  also:    5.55584 msg/s, 0.0233029 GB/s, 0.186423 Gbit/s over 1.440 s
  sent 0 (confirmed 0, timed out 0)  received 9 verified 8  mismatches 0 duplicates 0 missing 0
```

From the two JSON summaries (`stats.counters`, `reassembly_bytes_peak`):

```
sender   blocks_sent=23138 blocks_retransmitted=1155 filter_tx_dropped=1190
receiver blocks_received=23138 blocks_duplicate=26 reassembly_bytes_peak=16778688 rx_verified=8 rx_mismatches=0
```

Eight messages of 4 MiB (about 2890 blocks each), 1155 blocks sent again and
only those (selective retransmission), all 8 verified, bitmap-confirmed block by
block; the receiver's reassembly memory peaked at 16778688 bytes (4 MiB message
plus bitmap, four in flight). The sender's `retransmitted_bytes_share` of this
run is not quoted: it is wrong under the peer's own filter (F-014).

### (d) Profiles: `iops` 64 B and 1 KiB, `bulk` 1 MiB and 4 MiB (3 s each, unpinned)

`tools/report_pair.sh --expect-sources 1 -- --profile iops --size 64 --duration 3s` (and `--size 1KiB`);
`tools/report_pair.sh --profile bulk --expect-sources 1 -- --profile bulk --size 1MiB --duration 3s` (and `4MiB`).
Only the summaries are shown; the primary metric of `iops` is messages/s, of
`bulk` payload GB/s (10^9 bytes), both classes are printed in the `also` line.

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --profile iops --expect-sources 1
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --profile iops --size 64 --duration 3s
sender exit status 0
receiver exit status 0
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 34040.9 msg/s (wire rate, counted from tx_confirmed)
  also:    34040.9 msg/s, 0.00217862 GB/s, 0.017429 Gbit/s over 3.000 s
  sent 106214 (confirmed 106214, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 33376.4 msg/s (goodput, counted from rx_verified)
  also:    33376.4 msg/s, 0.00213609 GB/s, 0.0170887 Gbit/s over 3.182 s
  sent 0 (confirmed 0, timed out 0)  received 106215 verified 106214  mismatches 0 duplicates 0 missing 0
```

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --profile iops --expect-sources 1
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --profile iops --size 1KiB --duration 3s
sender exit status 0
receiver exit status 0
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 28787.5 msg/s (wire rate, counted from tx_confirmed)
  also:    28787.5 msg/s, 0.0294784 GB/s, 0.235828 Gbit/s over 3.000 s
  sent 90457 (confirmed 90457, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 26824.6 msg/s (goodput, counted from rx_verified)
  also:    26824.6 msg/s, 0.0274684 GB/s, 0.219747 Gbit/s over 3.372 s
  sent 0 (confirmed 0, timed out 0)  received 90458 verified 90457  mismatches 0 duplicates 0 missing 0
```

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --profile bulk --expect-sources 1
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --profile bulk --size 1MiB --duration 3s
sender exit status 0
receiver exit status 0
--- sender
summary: profile bulk, pattern uni, closed_loop, drain completed
  primary: payload_gbytes_per_s = 0.137203 GB/s (wire rate, counted from tx_confirmed)
  also:    130.847 msg/s, 0.137203 GB/s, 1.09762 Gbit/s over 3.004 s
  sent 395 (confirmed 395, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile bulk, pattern uni, receive_only, drain completed
  primary: payload_gbytes_per_s = 0.137237 GB/s (goodput, counted from rx_verified)
  also:    130.88 msg/s, 0.137237 GB/s, 1.0979 Gbit/s over 3.018 s
  sent 0 (confirmed 0, timed out 0)  received 396 verified 395  mismatches 0 duplicates 0 missing 0
```

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --profile bulk --expect-sources 1
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --profile bulk --size 4MiB --duration 3s
sender exit status 0
receiver exit status 0
--- sender
summary: profile bulk, pattern uni, closed_loop, drain completed
  primary: payload_gbytes_per_s = 0.13635 GB/s (wire rate, counted from tx_confirmed)
  also:    32.5083 msg/s, 0.13635 GB/s, 1.0908 Gbit/s over 3.015 s
  sent 99 (confirmed 99, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile bulk, pattern uni, receive_only, drain completed
  primary: payload_gbytes_per_s = 0.139978 GB/s (goodput, counted from rx_verified)
  also:    33.3734 msg/s, 0.139978 GB/s, 1.11983 Gbit/s over 2.966 s
  sent 0 (confirmed 0, timed out 0)  received 100 verified 99  mismatches 0 duplicates 0 missing 0
```

Pinned single numbers of the same four runs, next to the original's reference
numbers, are in `plans/m0-poc/findings/reference-original-numbers.md`.

### (e) Statistics CSV and JSON summary

`tools/report_pair.sh --expect-sources 1 -- --count 2000 --size 1KiB --stats-interval 100ms --csv S.csv --json S.json`

First rows and a few of the columns of `S.csv` (one `instance` row and one
`peer` row per sample, a final row at the end; the full column list is
`docs/stats-schema.json`, `docs/statistics.md`):

```
schema,t_ms,scope,peer,tx_packets,tx_bytes,tx_data_packets,rx_packets,rx_bytes
6,0,instance,,0,0,0,0,0
6,0,peer,0,0,0,0,0,0
6,101,instance,,2002,2088104,2001,837,55452
6,101,peer,0,2002,2088104,2001,837,55452
```

Excerpt of `S.json` (the sender's summary, fields in `docs/peer-summary.md`;
the final library statistics are under `stats`):

```
{
  "schema": 1,
  "tool": "mdp_peer",
  "profile": "iops",
  "pattern": "uni",
  "role": "sender",
  "tx_messages": 2000,
  "tx_confirmed": 2000,
  "tx_timed_out": 0,
  "primary_metric": "messages_per_s",
  "primary_value": 30975.3479,
  "primary_unit": "msg/s",
  "primary_label": "wire rate",
  "rate_source": "tx_confirmed",
  "verification_clean": true,
  "drain_completed": true,
  "exit_status": 0,
  "confirm_us_p50": 13631.487,
  "confirm_us_p99": 19960.952,
  "retransmitted_bytes_share": 0,
  ...
}
```

### (f) Corruption: checksum off against crc32

A seeded filter flips one payload bit in 30 % of the 1400-byte datagrams
(`--corrupt-rate 0.3 --corrupt-min-size 1400`), 60 messages, with
`FAST=packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60`:

`tools/report_pair.sh --expect-sources 1 --config checksum=off,$FAST --json R.json -- --size 1400 --count 60 --seed 3 --corrupt-rate 0.3 --corrupt-min-size 1400 --config checksum=off,$FAST`

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --expect-sources 1 --config checksum=off,packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60 --json /tmp/f_off.json
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --size 1400 --count 60 --seed 3 --corrupt-rate 0.3 --corrupt-min-size 1400 --config checksum=off,packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60
sender exit status 0
receiver exit status 1
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 10603.2 msg/s (wire rate, counted from tx_confirmed)
  also:    10603.2 msg/s, 0.0148444 GB/s, 0.118756 Gbit/s over 0.006 s
  sent 60 (confirmed 60, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 13748.1 msg/s (wire rate, counted from rx_verified)
  also:    13748.1 msg/s, 0.0192473 GB/s, 0.153978 Gbit/s over 0.003 s
  sent 0 (confirmed 0, timed out 0)  received 61 verified 41  mismatches 19 duplicates 0 missing 19
  FAILED: 19 messages failed verification; 19 messages missing
```

```
receiver JSON: rx_verified=41 rx_mismatches=19 rx_mismatch_checksum=19 verification_clean=false exit_status=1 malformed_checksum=0
```

The library cannot see the damage; the application receives it; only the
verification in `mdp_peer` finds it (19 damaged, and 19 counted missing because
the damaged payload carries no usable identity). The sender's exit status is 0:
it knows nothing. The same with `checksum=crc32`:

`tools/report_pair.sh --expect-sources 1 --config checksum=crc32,$FAST --json R.json -- --size 1400 --count 60 --seed 3 --corrupt-rate 0.3 --corrupt-min-size 1400 --config checksum=crc32,$FAST`

```
+ mdp_peer --listen 127.0.0.1:19000 --log-level warn --expect-sources 1 --config checksum=crc32,packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60 --json /tmp/f_crc32.json
+ mdp_peer --listen 127.0.0.1:19001 --dest 127.0.0.1:19000 --log-level warn --size 1400 --count 60 --seed 3 --corrupt-rate 0.3 --corrupt-min-size 1400 --config checksum=crc32,packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60
sender exit status 0
receiver exit status 0
--- sender
summary: profile iops, pattern uni, closed_loop, drain completed
  primary: messages_per_s = 416.632 msg/s (wire rate, counted from tx_confirmed)
  also:    416.632 msg/s, 0.000583285 GB/s, 0.00466628 Gbit/s over 0.144 s
  sent 60 (confirmed 60, timed out 0)  received 0 verified 0  mismatches 0 duplicates 0 missing 0
--- receiver
summary: profile iops, pattern uni, receive_only, drain completed
  primary: messages_per_s = 426.105 msg/s (goodput, counted from rx_verified)
  also:    426.105 msg/s, 0.000596547 GB/s, 0.00477238 Gbit/s over 0.141 s
  sent 0 (confirmed 0, timed out 0)  received 61 verified 60  mismatches 0 duplicates 0 missing 0
```

```
receiver JSON: rx_verified=60 rx_mismatches=0 rx_mismatch_checksum=0 verification_clean=true exit_status=0 malformed_checksum=23
```

Every damaged datagram was dropped by the checksum (`malformed_checksum`) and
sent again; the receiver got 60 intact messages. The test that pins both
behaviours is `corruption` in `tests/peer/run_peer_tests.py`.

## 4. Findings

| Id | Topic | Final disposition |
| --- | --- | --- |
| F-001 | Watermark was the highest confirmed id | wrong answer, fixed in P1-S6; regression test `tests/test_windows.cc`, `tests/test_properties.cc` |
| F-002 | Data never retransmitted | implemented in P1-S6 |
| F-003 | Received messages dropped, not queued | implemented in P1-S6 (`receive()`, bounded delivery queue) |
| F-004 | Only single-packet messages | implemented in P1-S7 |
| F-005 | Sizes from the wire unchecked | wrong answer, fixed in P1-S6; regression tests `tests/test_malformed.cc`, `tests/test_wire.cc` |
| F-006 | Global state, generator in the library | fixed: `mdp::context` (P1-S3), traffic generation in `src/peer/` (P1-S5); lints in the gate |
| F-007 | Peers never removed | idle eviction in P1-S6; re-creation by a stray packet and restarted peers stay (limitation; F-012) |
| F-008 | 1 ms sleep in the idle sender loop | left as is by design (Q-002); open question `sender-idle-wait`, P5 candidate |
| F-009 | Host-endian header, unused CRC | network order and checked CRC-32 in P1-S6 (wire change); checksum default under review in P1a-A5 |
| F-010 | Confirmation bookkeeping quirks | refuted in P1-S1 (probe `tools/witnesses/F-010`) |
| F-011 | Zero-size message `memcpy(nullptr, ..)` | wrong answer, fixed in P1-S6; `tests/test_malformed.cc` |
| F-012 | Second sender run drops to rate 0 (owner report) | suspected, open: phase P1a-A3 (ledger O-024) |
| F-013 | Current build far fewer packets/s than the original (owner report) | suspected, open: phase P1a-A2; fresh reference numbers in `plans/m0-poc/findings/reference-original-numbers.md` (the S1 numbers were taken under 1 % netem) |
| F-014 | `retransmitted_bytes_share` of `mdp_peer` near zero under its own drop filter | found in S9, witness `tools/witnesses/F-014/run.sh`, open: fix in the peer (P1a) |

## 5. Known limitations

Documented in the product (`README.md`, `docs/`) and filed as open questions in
`plans/m0-poc/open_questions/README.md`; those that are wrong answers have a
finding.

- **Reassembly timeout releases partial state**: the sender then ends the message as `timeout` (outcome unknown, not delivered); `docs/protocol.md`, the library warns at start when the timeout is short (`reassembly-release`).
- **No flow or congestion control**: a few percent of blocks are sent again even at 0 % loss when the retransmission timeout is short against the round trip under load (seen with a 10 ms timeout in the tests) (`no-flow-control`; roadmap M2).
- **Sender memory bounded by message count, not bytes** (`sender-memory-bytes`).
- **F-008**: the sender sleeps 1 ms when idle; untouched by design (`sender-idle-wait`).
- **Reserved config keys**: `peer_start_heartbeat_timeout` and `max_confirmation_delay` are accepted and stored, not used (`docs/config-keys.md`; `reserved-config-keys`).
- **Session restart and ids not recognised** (F-012; ledger O-004, O-024).
- **IPv4 only** (ledger O-011).
- **Delivered confirmation is best effort** (`delivered_by_peer` may be missing; `delivery_timeout` follows) (`delivered-best-effort`).
- **`mdp_peer` one-way times** are valid on one host only (ledger O-006).
- **F-014** until fixed: no number from `retransmitted_bytes_share` with fault flags.

Phase P1a (`plans/m0-poc/p1a-refinements/`) takes up: F-012 (A3), F-013 (A2),
the size model (A4), the checksum (A5), the buffer design (A6), libraries and
the peer's address options (A0, A1).

## 6. How to re-take everything here

```
git worktree add build/s9-gate HEAD && (cd build/s9-gate && meson setup build -Dwarning_level=3 && ninja -C build)
PEER=build/s9-gate/build/src/peer/mdp_peer tools/report_pair.sh <receiver flags> -- <sender flags>
tools/report_original_contrast.sh
tools/witnesses/F-014/run.sh
./run_tests.sh && meson test -C build --suite heavy
```
