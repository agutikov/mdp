# mdp_peer

`mdp_peer` (`src/peer/`) is the load generator, receiver and verifier built on
the public API only. One executable plays every role: flags and a library
configuration string select the traffic, nothing else is needed. The command
line is not a stable interface. `mdp_peer --help` lists every flag.

```
# receiver: waits for one source to finish, then reports
mdp_peer --expect-sources 1
# sender: 10000 messages of 64 B to it (a bare port means this host)
mdp_peer --dest 9000 --count 10000
# bulk: 1 MiB messages, 4 in flight, for 10 s
mdp_peer --profile bulk --dest 9000 --duration 10s
```

## Endpoint

Without `--listen` the peer binds `0.0.0.0` on the first free UDP port from
`--port-base` (default 9000), trying at most `--port-tries` (100) consecutive
ports, and fails with a clear error when none is free. The bound endpoint is
printed on the first line (`listening on ADDR:PORT`) and is the `listen` field of
the JSON summary. `--listen` takes `HOST:PORT` (used as given; port 0 lets the
system choose), `:PORT` (wildcard host) or `HOST` (port searched as above).

`--dest` takes `HOST:PORT[@weight]` or a bare `PORT` (`127.0.0.1`).

A peer is addressed by the source address the other side sees, so only the
sender has to be told the receiver's port. A socket bound to `0.0.0.0` receives
on every interface and answers (confirmations, responses) to the source address
of the datagram it received; one bound to a specific interface address receives
only what is sent to that address. A test pins it: two peers started without
`--listen`, the sender knows only the receiver's port.

## Roles and patterns

A peer without `--dest` only receives; with one or more `--dest addr:port[@weight]`
it also generates (messages are spread over the destinations by weight,
deterministically). `--pattern`:

| Pattern | Meaning |
| --- | --- |
| `uni` | the peers with a destination send, the others receive |
| `bi` | every peer has a destination and both send and receive (needs `--dest`) |
| `reqresp` | messages are requests; every peer that receives one answers it with a message of the same size (`--answer-size` changes that); the requester measures the round trip time and keeps `--outstanding` requests open |

## Load

- `--size`: `N` (fixed), `a,b,c` (one of the listed, equal chance), `min-max`
  (uniform), `a:w1,b:w2` (weighted mix). Suffixes `B`, `KiB`, `MiB`, `GiB`. The
  smallest message is 56 bytes (the test header, below). The sequence of sizes
  and destinations depends only on `--seed`. The largest message follows from
  the block size: 7.9 MiB with the default 1 KiB blocks, 127.5 MiB with
  `--block-size 4KiB`, 511 MiB with `--block-size 8KiB` (or a lower
  `max_message_size` in `--config`); a `--size` above it is refused at start.
  Both peers need the same `--block-size` (1KiB, 4KiB or 8KiB; the MTU must be
  1500 for 1 KiB and 9000 for the others; a datagram larger than the MTU of the
  route to a `--dest` is an error at start, nothing is sent).
- `--answer-size`: the size of the answers a peer gives to requests (`reqresp`), same
  syntax as `--size`, drawn from the answering peer's own `--seed`; default: the size of
  the request. It is a flag of the responder: with the requester's `--size 64` and the
  responder's `--answer-size 4KiB` the requests are small and the answers 4 KiB (a read);
  with `--size 4KiB` and `--answer-size 64` the reverse (a write). An answer carries the
  test header like every message, so the smallest is 56 bytes, and the same checks apply
  to both directions. It is held to the same largest message as `--size`.
- `--rate`: `Nmsg/s`, `Nbps` (payload bits per second; `k`, `M`, `G` allowed),
  `N%` of `--reference` (a rate), or `max` (the default).
  A finite rate is **open loop**: message *n* has the intended send time
  `start + n / rate`, a late message is sent at once without shifting the
  schedule (no sleep per message; the generator sleeps until a deadline only).
  `schedule_lag_max_us` and `late_sends` in the summary say how far behind it
  was. `max` is **closed loop**: at most `--outstanding` messages in flight (a
  message is done when the peer confirmed it; in `reqresp` when its response
  arrived).
- `--duration`, `--count`: generation stops at whichever comes first (a sender
  with neither runs 10 s). `--warmup` leaves the first part of the generation
  out of the rates (it needs a longer `--duration`).
- `--profile` only sets defaults; every flag overrides them.

| | `iops` | `bulk` |
| --- | --- | --- |
| messages | `--size 64` | `--size 1MiB` |
| closed loop | `--outstanding 4096` | `--outstanding 4` |
| statistics samples | every 100 ms | every 1 s |
| primary metric | `messages_per_s` (msg/s) | `payload_gbytes_per_s` (GB/s, 10^9 bytes) |
| also reported | GB/s, Gbit/s, packets/s, CPU per message, latency percentiles | msg/s, CPU per byte, completion time (`oneway_*`, `confirm_*`), `retransmitted_bytes_share`, `reassembly_bytes_peak` |

Both profiles report both classes of numbers in every run; the profile names the
one that is primary.

## Verification

On by default (`--no-verify` turns it off). Every message carries the test
header below and a deterministic fill; the receiver checks the size, the
checksum and the fill, and per source number the sequence: **duplicates**,
**missing** sequence numbers and a **mismatch** count for anything that is not
what a peer sends. When a sender ends it sends an end-of-stream marker with the
number of messages it sent to that destination, so a receiver can also see
missing messages at the end of a stream. A message that arrives damaged cannot
be attributed to a stream and counts as one missing message of any stream when
a receiver decides that the streams are complete.

### The test payload

This is the layout of the peer's own test messages, not of the protocol.
Integers are little endian.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 8 | magic `MDPEPER1` |
| 8 | 4 | kind: 1 data, 2 request, 3 response, 4 end of stream |
| 12 | 4 | `src`: source number of the sender (`--id`, default the listening port) |
| 16 | 8 | `seq`: 1, 2, 3 ... per (sender, receiver, stream); responses have their own count; 0 for the end marker |
| 24 | 8 | `send_ts`: steady clock, nanoseconds, when the message was built |
| 32 | 8 | `ref_seq`: response: the request's `seq`; end marker: number of messages sent |
| 40 | 8 | `ref_ts`: response: the request's `send_ts` |
| 48 | 4 | total size of the payload |
| 52 | 4 | CRC-32 of the whole payload with this field read as zero (0 when verification is off) |
| 56 | n - 56 | fill: 64-bit words of a hash of (`src`, `seq`, kind, word number) |

`send_ts` is meaningful across processes on one host only (one steady clock):
`oneway_*` and `rtt_*` are valid there and nowhere else.

## Draining, exit status

When generation ends the peer sends the end markers and **drains**: it waits
until every message it sent was confirmed or given up (and in `reqresp` answered),
every response it owes was sent, and, with `--expect-sources N`, until `N`
sources announced their end and everything they announced has arrived, for at
most `--drain-timeout` (30 s). It then keeps answering for `--linger` (500 ms)
so that its last confirmations reach the other side, stops the library with
the stop sequence (a short budget for each part, while the
peer's own threads still take messages and events: what the library confirmed is
verified, a message a closing peer refused is counted as `tx_refused`, known not
delivered), and writes the summary. A receiver without `--expect-sources` runs
until `--duration` or SIGINT/SIGTERM.

The exit status is 0 unless a **verdict** failed (see [metrics/13-verdicts.md](metrics/13-verdicts.md)):
a mismatch, a duplicate or missing message, a message given up by the library (its
outcome would be unknown) or a count that does not add up, a drain that did not
complete or an expected source that did not end, memory that grew without bound,
a library failure, a clock that stepped. It is 1 otherwise (the summary's `failure` gives the
details of the failed verdicts), 2 for a usage or setup error, also when a file of the
results (`--json`, `--verdicts`, `--summary-csv`, `--csv`) cannot be opened or written:
it is named on standard error. A verdict that could not be
judged (verification off, a series too short for a fit) is not a failure: it is reported as
unavailable and the run is not eligible for goodput claims.

## What the numbers mean

- **Window.** Rates are computed over the window from the end of the warm-up to
  the end of the generation (`window_basis` `duration`), or, for runs limited
  by `--count` and for pure receivers, to the last completion (`count`,
  `receive`).
- **Goodput.** `primary_label` is `goodput` only when the rate counts messages
  received and verified (`rate_source` `rx_verified`), verification was on, no
  verdict failed, the run was clean and the drain completed; otherwise it is `wire rate` (a sender
  alone counts what the peer confirmed, which it did not verify itself).
- **CPU.** `cpu_ns_per_msg` and `cpu_ns_per_byte` are the CPU time of the whole
  process (user plus system, `getrusage`) over the window divided by the
  messages (bytes) sent plus received in it. `cpu_*_thread_s` come from
  `/proc/self/task/*/stat` (clock tick resolution). No further measurement
  method is defined yet: these are counts, not a benchmark result.
- **Latency.** `confirm_*` is the time from `send()` to the received
  confirmation (the sender's view, per message); `oneway_*` the time from
  building a message to receiving it (same host); `rtt_*` the round trip of a
  request. Percentiles are log-linear histogram buckets (never below the true value, less than 12.5%
  above it); every histogram has p50, p90, p95, p99, p99.9 and the maximum.
  `confirm_intended_*` and `rtt_intended_*` count from the intended send time of an open loop
  (`start + n / rate` for message `n`) instead of the moment the message was built: they equal the
  plain figures plus the lag of the generator behind its schedule, so a stall of the generator
  shows in them and not in the plain ones (`late_sends`, `schedule_lag_max_us` say how much). A closed
  loop has no intended time and these histograms stay empty.
- **Library timing.** The library's own histograms (`latency_histograms=true`, passed as
  `--config latency_histograms=true`) and message trace are in the `stats` object of the JSON
  summary; see [statistics.md](statistics.md#timing). They are off unless asked for.
- `retransmitted_bytes_share`: the library's retransmitted data datagram bytes over
  all datagram bytes it decided to send (`tx_decided_retransmission_bytes` over
  `tx_decided_bytes`), counted before this peer's fault filter: a retransmission the
  filter drops counts, a duplicate it makes does not. `reassembly_bytes_peak`
  is the highest `reassembly_bytes` gauge in samples taken every 20 ms.

## Library configuration

`--config` takes any key of the library ([config-keys.md](config-keys.md); `--help` lists them) as `key=value`
pairs. Among them are the sizes of the instance: `receive_slots` (datagrams one receive call takes), `send_slots`
(datagrams the sender thread prepares in one round) and
`max_data_datagrams_per_peer`, `max_confirmation_datagrams_per_peer` and
`max_closing_datagrams_per_peer` (datagrams for one peer in one round), and
`max_rx_held_datagrams` (what a packet filter may hold back of what is received).
`max_backoff_doublings` sets how often the waits of retransmissions double. Each side
has its own: they change speed and memory, not what is delivered, and the two peers need not agree.

## CPU placement

`--cpu-sender` and `--cpu-receiver` set the library keys `sender_cpu` and
`receiver_cpu`; `--cpu-app` pins the peer's own threads (the main thread, the
generator, the receiving and the event thread) to a list such as `2` or `2-3`.
Threads are named `mdp-send`, `mdp-recv`, `peer-gen`, `peer-rx`, `peer-evt`.

## Faults

`--drop-rate`, `--dup-rate`, `--reorder-rate`, `--corrupt-rate` and `--seed` install
a seeded `mdp::loss_filter` on what this peer **sends**. `--corrupt-rate`
flips one payload bit of a datagram of at least `--corrupt-min-size` bytes: with
the library's `checksum=crc32c` the receiver drops it and the sender retransmits;
with `checksum=off` (the default) the damaged payload reaches the application and the
verification reports a mismatch. With the checksum off a corrupted confirmation
datagram can be believed, so set `--corrupt-min-size` above the size of a
confirmation when corrupting. These are tests without privileges; `tc netem` is
the way to test a real network.

Scripted faults are deterministic, chosen by position, and need no seed. `--script RULE`
(repeatable) is `ACTION@FIRST[xCOUNT][/PERIOD][+DELAY]`: the data datagrams this peer sends are
numbered from 1 (confirmations and heartbeats are not counted; resends are), and the rule
applies to those at position p with `p >= FIRST` and `(p - FIRST) < COUNT`, or, with a period,
`(p - FIRST) % PERIOD < COUNT`. `drop@3` loses the 3rd datagram, `drop@4x3` a burst of 3 from the
4th, `drop@5/5` every 5th, `dup@3/3` sends a copy of every 3rd, `delay@2/4+100ms` holds every 4th
from the 2nd back by 100 ms so that it arrives behind the ones sent meanwhile (a reorder window).
`--outage T` drops everything this peer sends, confirmations and heartbeats too, for `T` from its
first data datagram. In a `reqresp` run with either, `request_recovery_known` is true when a
datagram was dropped and a request took a retransmission timeout or more, and
`request_recovery_ms` is the time from the last datagram the filter dropped to the completion of
the latest such request.

## Output

- Standard output: the state line once a second (packet and byte rates, peer
  watermarks) and a summary at the end; `--quiet` prints neither.
- `--csv PATH`: the library statistics as a time series, one row per
  `--stats-interval` and a last one at the end (format and columns:
  [statistics.md](statistics.md)).
- `--json PATH`: the summary, one JSON object: the fields in
  [peer-summary.md](peer-summary.md), a `sources` array and the final library
  statistics under `stats`. `--summary-csv PATH`: the flat fields as one CSV row.
  The schema is [peer-summary-schema.json](peer-summary-schema.json), versioned
  by `schema`.
- `--verdicts PATH`: the verdicts of the run and the evidence they rest on, one
  JSON object ([metrics/verdict-fields.md](metrics/verdict-fields.md), schema
  [verdict-schema.json](verdict-schema.json), versioned by `verdict_schema`).
  `--rss-slack`, `--rss-limit` and `--clock-step-limit` set the limits of the memory and clock
  verdicts. `mdp_peer --evaluate PATH` reads such a document, evaluates its evidence again,
  prints the verdicts and exits 1 when the run is not eligible. `tools/verify_run.py` does
  that for the documents of a run (one peer or a pair), validates them against the schema and
  compares them with the summaries.
- A run of several peers is kept as one record: `run.json` (the fingerprint, and for
  every peer its summary, its collectors' document and its verdicts, and the verdicts of the
  run) and `series.csv` (the statistics series of every peer). Layout and fields:
  [run-record.md](run-record.md); `tools/validate_run.py DIR` checks a run against
  [run-schema.json](run-schema.json), and `tools/collect/run_collected.py` writes one.
