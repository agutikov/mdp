# Buffer layout: header iovec, payload iovec, application headers (P1a-A6, O-023)

Design note, no library code. Question (ledger O-023, owner's layout rule R-17):
how datagrams are laid out in memory on both sides, where an application header
goes, and how a receiver hands over a message without reassembling it by copy,
so that M3 (zero-copy datapath) starts from a decided model. **The
owner agreed with the recommendation of section 7 (O-023, recorded as
[Q-010](../../decisions/Q-010-buffer-layout.md)).** Evidence from two probes under `tools/probe_buffer_layout/`
(`run.sh`, output in `build/probe_buffer_layout/result.txt`, numbers below from
the run of section 6). Cited by nothing in the product.

Symbols: `H` = 20 (MDP header, `src/mdp/wire.h:5`), `B` = `block_size` (1, 4 or
8 KiB), `A` = application header size, `D` = application data bytes of one
command, IPv4 + UDP = 28 bytes, so the largest UDP payload is 1472 at MTU 1500
and 8972 at MTU 9000. Offsets are bytes from the start of the datagram (wire) or
of the named memory area.

## 1. What exists today

| Side | Step | Copy | Where |
| --- | --- | --- | --- |
| send | `send()` copies the caller's bytes into a `shared_ptr<const buffer>` | 1 | `src/mdp/messaging.cc:89` |
| send | each (re)transmission copies the block into a contiguous `H + B` send slot | 2 (per transmission) | `src/mdp/sender.cc:247`, `:252` |
| send | kernel copies the slot into an skb | kernel | `sendmmsg` |
| receive | kernel copies into one contiguous `H + B` slot per datagram | kernel | `src/mdp/receiver.h:35-49` |
| receive | a single-block message is copied out of the slot into a new `buffer` | 1 | `src/mdp/receiver.cc:153` |
| receive | a block of a larger message is copied into the reassembly buffer at `b * B` | 1 | `src/mdp/receiver_window.cc:128` |
| receive | `receive()` copies the queued buffer again ("API boundary") | 2 | `src/mdp/messaging.cc:238` |

Receive slots today are one iovec each, packed back to back (`src/mdp/receiver.h:40-49`):

| Slot `i` (B = 1024) | Offset in the slot array | Length | Alignment of the address |
| --- | --- | --- | --- |
| header | `1044 * i` | 20 | 4 bytes (1044 = 4 * 261) |
| payload | `1044 * i + 20` | up to 1024 | 4 bytes; never 512 or 4096 |

So the payload of a received datagram is never sector- or page-aligned, and
every received byte is copied twice in user space before the application sees
it. The second receive copy has no reason to exist any more: the queue entry owns
its `buffer` (`src/mdp/instance.h:32-38`), a move would do (listed in
[performance-issues.md](performance-issues.md), R-4). The rest is the layout
question of this note.

## 2. Two iovecs per datagram

Each posted receive message gets two iovecs: a header slot from a small header
array and a payload block from a block pool. The kernel fills iovecs in order,
so the first `H` bytes land in the header slot and the rest in the block. No
tail field exists (the checksum is in the header since A5, Q-009), so nothing
has to be read back from the end of the block.

| Area | Offset of entry `i` | Length posted | Alignment | Holds |
| --- | --- | --- | --- | --- |
| header array | `32 * i` | 20 | 32 (two headers per cache line) | MDP header of datagram `i` |
| block pool, `B` = 1024 | `1024 * j` (block `j`, any free one) | 1024 | 1024 | payload of datagram `i` |
| block pool, `B` = 4096 or 8192 | `B * j` | `B` | 4096 (page) | payload of datagram `i` |

Worked example, `B` = 1024, a batch of three datagrams: data block 3 of message
7 (1044 bytes), a confirmation (60 bytes), the last block of message 9 (20 + 300
bytes). Posted: header slots 0, 1, 2; pool blocks 17, 4, 23 (whatever was free).

| Datagram | Header slot bytes | Pool block | Bytes in the block | Block after processing |
| --- | --- | --- | --- | --- |
| data, message 7 block 3 | slot 0, offsets 0-19 | 17 | 0-1023 | kept: reference stored at index 3 of message 7's block list |
| confirmation | slot 1, offsets 32-51 | 4 | 0-39 | parsed, block 4 reposted at once |
| data, message 9 last block | slot 2, offsets 64-83 | 23 | 0-299 | kept: index of the last block of message 9 |

The next `recvmmsg` posts slots 0-2 again with blocks 4 and two fresh ones from
the pool. A datagram longer than `H + B` is still reported with `MSG_TRUNC` and is
malformed, as today.

Alignment question: is a 4 KiB-aligned payload start possible at all? Only with
the header in its own iovec (a single-iovec slot puts the payload at offset 20,
section 1). With two iovecs any alignment of the block is free to choose; what
alignment is needed is section 6.

## 3. Where the application header goes

Variants (owner's a-d, plus c2 found while working the examples):

* **a. Runtime third iovec.** A per-context setting `A`; every datagram is
  `[MDP H][app A][data]`, the receiver posts three iovecs.
* **b. Compile-time third iovec.** Same wire layout as a; `A` is a template
  parameter of the context.
* **c. App header in the payload.** The message is `[app A][data D]`; MDP knows
  nothing about it. **c-pad**: the header is padded to one block, `[app A][zero
  B - A][data D]`, so the data starts at a block boundary.
* **c2. App header as a trailer.** The message is `[data D][app A]`: all blocks
  but the last carry pure, aligned data; the last carries the tail of the data
  and the header (or only the header when `D` is a multiple of `B`).
* **d. Two MDP messages.** A header message (`A` bytes) and a data message (`D`
  bytes) as one command; needs a protocol feature: ordered groups.

Wire layout of one datagram, variant a/b, `B` = 1024, `A` = 32:

| Bytes | Field | Iovec on receive |
| --- | --- | --- |
| 0-19 | MDP header (flags + id, size, block, checksum) | 0: header slot |
| 20-51 | application header (same bytes in every block of the message) | 1: app-header slot |
| 52-1075 | data block `b` of the message | 2: pool block |

MTU limits for a third iovec: `A` <= 1472 - 1044 = 428 at `B` = 1 KiB and MTU 1500;
`A` <= 8972 - 4116 = 4856 at 4 KiB and `A` <= 8972 - 8212 = 760 at 8 KiB, MTU 9000.

Message layout, variant c and c2, `B` = 1024, `A` = 32, `D` = 4096 (offsets in
the MDP message; block `b` holds message bytes `[1024 b, 1024 b + 1024)`):

| Block | c: holds | c: data offset of its first data byte | c2: holds | c2: data offset |
| --- | --- | --- | --- | --- |
| 0 | app header (0-31) + data 0-991 | 0 (at block byte 32) | data 0-1023 | 0 (block byte 0) |
| 1 | data 992-2015 | 992 | data 1024-2047 | 1024 |
| 2 | data 2016-3039 | 2016 | data 2048-3071 | 2048 |
| 3 | data 3040-4063 | 3040 | data 3072-4095 | 3072 |
| 4 | data 4064-4095 (32 bytes) | 4064 | app header (32 bytes) | - |

In c no data byte at a multiple of 1024 starts a block: a block can never go to a
device as it is. In c2 every data block is a pure aligned block, and the extra
datagram is 52 bytes instead of a full block.

### Worked comparison: one 4 KiB write command with a 32-byte header

`D` = 4096, `A` = 32. "Bytes" are UDP payload bytes of all datagrams (MDP
headers included); overhead is relative to `D`.

| Variant | `B` = 1 KiB, MTU 1500: datagrams, bytes, overhead | `B` = 4 KiB, MTU 9000: datagrams, bytes, overhead | Data blocks aligned | Messages to track | Protocol change | API change |
| --- | --- | --- | --- | --- | --- | --- |
| no header (reference) | 4, 4176, 2.0 % | 1, 4116, 0.5 % | yes | 1 | - | - |
| a / b (third iovec) | 4, 4304, 5.1 % | **1**, 4148, 1.3 % | yes | 1 | no wire change; size field counts data only | `send(peer, hdr, data)`, `received_message::app_header`; a: config key, b: template |
| c (in payload) | 5, 4228, 3.2 % | 2, 4168, 1.8 % | **no** | 1 | none | none |
| c-pad (padded to a block) | 5, 5220, 27.4 % | 2, 8232, 101 % | yes | 1 | none | none |
| c2 (trailer) | 5, 4228, 3.2 % | 2, 4168, 1.8 % | yes | 1 | none | none |
| d (two messages, a group) | 5, 4228, 3.2 % | 2, 4168, 1.8 % | yes | **2** | group flag, group id and count, group outcome | `send_group`, grouped delivery and events |

What the table says:

- Bytes hardly separate the variants (except c-pad, which is ruled out by its
  bytes). **Datagrams and messages do**: c, c2 and d cost one more datagram per
  block-sized command (+25 % at 1 KiB blocks, +100 % at 4 KiB blocks), and d one
  more message. P1a-A2 measured the per-datagram and especially the per-message
  bookkeeping as what limits the current build
  ([throughput-gap.md](throughput-gap.md)), not bytes. For commands whose data is
  exactly block-sized (the storage case), a is the only variant with one
  datagram per block and no extra message.
- When `D + A <= B` (small commands), c costs nothing extra and needs nothing.
- a makes every block self-describing: the header (with an LBA or object offset)
  plus the MDP block index give the destination of a block before the rest of the
  message arrives. Using that needs one more feature: per-block hand-over (today
  a message is delivered whole); without it a's benefit is only the datagram
  count.
- b against a: the difference is one runtime branch and an iovec count per
  datagram, against a syscall per batch and the bookkeeping per message; no
  measurable gain is expected, and it makes the context a template (one build
  per header size). Not recommended unless P5 measures otherwise.
- d is needed only when the header and the data have separate lives (metadata of
  an object larger than any message, or a header the receiver must act on before
  the data arrives). Ids to one peer are consecutive per call order, so an
  application could pair `k` and `k + 1` itself, but only with one sending thread
  per peer and no outcome for the pair; the protocol feature is the robust form.

## 4. Receiving without a reassembly copy

Model: the header array and the block pool of section 2; a received message is a
**list of block views** in block-index order instead of one contiguous buffer.

| Concern | Proposal |
| --- | --- |
| Placement | A block cannot be placed by index before it arrives (`recvmmsg` posts buffers first, section 6 H3). It lands in any free pool block; the receiver stores the block's reference at index `b` of the message's list (the index is in the header). Out-of-order arrival costs nothing; a duplicate block releases its pool block at once. |
| Ownership | One owner at a time: receiver (posted), message under reassembly, delivery queue, application. A unique handle with a deleter that returns the block to the pool; a reference count only if the application wants to share a view (`message` copy = refcount bump, opt-in). |
| Release | When the application drops the message (or each block view). The pool is filled by the application threads and drained by the receiver thread: a multi-producer free list, or per-thread caches returned in batches. |
| Small payloads | A 100-byte message would hold a 1 KiB block (8 KiB at `B` = 8 KiB) until consumed. Copy payloads below a threshold (e.g. `B / 4`) into an exact-size buffer and repost the block at once (the "copybreak" of NIC drivers); one copy of a small payload is cheaper than the held memory. |
| Pool limit | Pool size >= blocks posted per `recvmmsg` (1024 today, `src/mdp/protocol.h:7`) + a reserve + blocks of incomplete messages (`max_reassembly_bytes / B`) + blocks of the delivery queue. Today `max_rx_queue` = 100000 messages; at one 1 KiB block each that is about 100 MiB of blocks, so the limit moves from a message count to a block count. |
| Pool empty | The reserve keeps confirmations and heartbeats readable (a confirmation needs a buffer too, and losing them stalls every sender). Data datagrams read into the reserve with no block to keep them are dropped unconfirmed and counted: back-pressure by loss, as `rx_queue_full` today. An application that never consumes stalls its peers, visibly. |
| Contiguity | `linearize()` (one explicit copy into a contiguous, optionally aligned buffer) for code that wants one span; a single-block message is contiguous already, and is handed over with no copy. |
| GRO trains | With `UDP_GRO` one posted message receives a train of segments of one peer; posting `[header slot][block]` pairs as its iovec list scatters every segment into its own pair (probe, section 6 H4). |

API sketch (M3, not now): `received_message` gets `blocks()` (a span of
`block_view{ const std::byte* data; size_t size; }`) and `linearize(align)`;
`payload` as a contiguous `mdp::buffer` stays as the PoC type and, if kept,
becomes the linearized form.

## 5. Impact on what exists

| Part | No change (M0) | Send-side two iovecs (P5) | Receive pool (M3) | a / b | d |
| --- | --- | --- | --- | --- | --- |
| `mdp::buffer` | stays | stays (send copy stays, `send()` takes a span) | stays as linearized form | stays | stays |
| `send()` | - | none: the slot gets `[header slot][view into the shared payload]`, the per-transmission copy goes | none | header argument | group call |
| `receive()` / `received_message` | - | none | block list + `linearize()` | `app_header` member | group delivery |
| config | - | none | pool size, copybreak threshold | a: `app_header_size` | none |
| wire | - | none | none | none (size counts data) | group fields |
| limits | `max_rx_queue` (messages) | - | block count instead of message count | - | per group |

What P5/M3 would measure to choose (with `mdp_peer` and a storage-style
generator, one variant at a time): copies per message (bytes copied / bytes
delivered, from a counting hook in test builds), CPU cycles per delivered byte
(`perf stat` cycles over goodput), first-byte latency (first datagram of a
message read to the application holding its data), memory held per in-flight
byte (pool blocks / bytes), and drops counted against the pool limit under a
slow consumer.

## 6. Alignment hypotheses and the probes

Probes: `tools/probe_buffer_layout/run.sh` builds and runs
`probe_odirect.cc` (O_DIRECT `pwritev` layouts on the device of this checkout)
and `probe_udp_offload.cc` (UDP GSO/GRO scatter, a rate comparison, MSG_ZEROCOPY
on loopback). Conditions: Linux 7.3.4, AC power, platform profile `performance`, EPP
`performance`, governor `powersave` (intel_pstate); one run of each probe.

**H1. Direct I/O without a user-space copy.** Device 259:4 (the NVMe partition
holding this checkout, ext4): `logical_block_size` 512, `physical_block_size`
512, `dma_alignment` 3, `virt_boundary_mask` 4095, `max_segments` 129,
`max_sectors_kb` 512; `statx` `STATX_DIOALIGN` of a file: memory 4, offset 512.

| Layout of one `pwritev` | Accepted | µs per write | Device requests per write |
| --- | --- | --- | --- |
| 4 KiB, 1 iovec, 4 KiB-aligned | yes | 7.2 | 1.00 |
| 4 KiB, 4 iovecs of 1 KiB, contiguous in one page | yes | 22.9 | 4.00 |
| 4 KiB, 4 iovecs of 1 KiB, 1 KiB-aligned, one per page | yes | 15.3 | 4.00 |
| 4 KiB, 4 iovecs of 1 KiB, 1 KiB-aligned, 2 KiB slots | yes | 15.3 | 4.00 |
| 4 KiB, 4 iovecs of 1 KiB at offset 20 of 2 KiB slots (header first in the slot) | yes | 16.4 | 4.00 |
| 4 KiB, 4 iovecs of 1 KiB at offset 24 of 2 KiB slots | yes | 15.4 | 4.00 |
| 4 KiB, 8 iovecs of 512, 512-aligned | yes | 19.8 | 8.00 |
| 4 KiB, 1 iovec at offset 20 (one-iovec datagram slot) | yes | 10.4 | 1.00 |
| 1 KiB, 1 iovec, 1 KiB-aligned | yes | 21.3 | 1.00 |
| 8 KiB, 2 iovecs of 4 KiB, 4 KiB-aligned | yes | 13.1 | 1.00 |
| 8 KiB, 8 iovecs of 1 KiB, 1 KiB-aligned | yes | 17.4 | 8.00 |

Confirmed in part. **Correctness**: this device needs only 4-byte memory
alignment and 512-byte lengths and offsets; every layout was accepted, including
1 KiB pieces at offset 20 of their slots, so a pool block of any of the proposed
alignments can go to `pwritev(O_DIRECT)` as it is. **Cost**: a write built from
sub-page iovecs became one device request per iovec (4 KiB from four 1 KiB
pieces: 4 requests, even when the pieces are contiguous in one page), while
page-aligned, page-sized pieces merge into one request (8 KiB from two 4 KiB
pieces: 1 request). That matches the NVMe virtual boundary (`virt_boundary_mask`
4095: inside one request every segment but the first must start, and every
segment but the last must end, on a page boundary); the kernel did not merge the
separate iovecs into one segment. A single 1 KiB write takes about three times as long
as a 4 KiB one (21.3 against 7.2 µs; the drive presumably works in 4 KiB units
internally while it reports 512-byte sectors). Times vary by up to about 40 % between
runs (three runs taken, the table is the committed one); request counts did not
vary. The contiguous 4-piece layout was the slowest 4-piece layout in all three;
its cause is not attributed.
So: sector alignment suffices to be **accepted**; page-aligned page-sized
blocks are what keeps one request per 4 KiB on NVMe. With 1 KiB blocks a storage
application gets direct I/O without a copy but at one device request per block,
or linearizes into an aligned 4 KiB buffer (one copy) to get one request. The
numbers are one run each on a shared device (background I/O counts too).

**H2. Page-sized payloads need jumbo frames.** By arithmetic: `H + 4096` = 4116
and `H + 8192` = 8212 exceed 1472; at MTU 1500 a 4 KiB block travels as 3 IP
fragments (1480 + 1480 + 1164 bytes of IP payload), so one lost fragment loses the
datagram (about 3 times the loss rate of a single packet) and the reassembly
memory of the receiving host is shared (`net.ipv4.ipfrag_high_thresh` here 4 MiB,
`ipfrag_time` 30 s). Confirmed. **Loopback hides this**: `lo` has MTU 65536
here (the Wi-Fi and docker interfaces 1500), so every benchmark on `127.0.0.1`
sends 4 and 8 KiB blocks unfragmented. Benchmarks of 4/8 KiB blocks need a real
interface with MTU 9000, or are labelled loopback-only.

**H3. A block cannot be placed by index before it arrives.** Confirmed by
construction: `recvmmsg` takes buffers before anything is known about what will
arrive. Section 4 places by reference; variant a (third iovec) lets each block
be processed independently, which removes reassembly for storage-style traffic
once per-block hand-over exists.

**H4. GSO/GRO conflicts with a pure-data layout.** **Refuted for segments of one
size.** One `sendmsg` with `UDP_SEGMENT` = `H + B` and the iovec list `[h0][d0][h1][d1]...`
sends the train; on the receiving socket with `UDP_GRO`, one `recvmsg` with the
iovec list `[H slot][B block][H slot][B block]...` got the whole coalesced train
and every header and every payload landed in its own iovec:

| Sent (one `sendmsg`, `UDP_SEGMENT` = `H + B`) | Received (one `recvmsg`, `UDP_GRO`) | Every header and payload in its own iovec |
| --- | --- | --- |
| 8 segments, `B` = 1024 (8352 bytes) | 8352 bytes, GRO segment size 1044 | yes |
| 7 segments of 1024 + one of 300 (7628 bytes) | 7628 bytes, GRO segment size 1044 | yes (last payload iovec got 300 bytes) |
| 8 segments, `B` = 4096 (32928 bytes) | 32928 bytes, GRO segment size 4116 | yes |

The kernel copies the coalesced buffer into the iovecs in order; because every
segment has the same size (only the last may be shorter), the boundaries fall
exactly on the iovec boundaries. Conditions: one train holds datagrams of one
flow (one peer); the receiver must post as many pairs as the longest train (64
segments per GRO packet, i.e. 128 iovecs, under `UIO_MAXIOV` 1024); the
receiver reads the segment size from the `UDP_GRO` control message and checks it
equals `H + B`. Rate on loopback, `B` = 1024, one sender and one receiver thread:
`sendmmsg`/`recvmmsg` in batches of 32 moved 0.97 M datagrams/s, trains of 32
segments with GRO 8.5 M datagrams/s (8.7 times); at `B` = 4096 (trains of 15
segments, the 64 KiB limit) 0.58 against 1.23 M datagrams/s (2.1 times). On loopback a train stays one
skb end to end; through a NIC the gain depends on segmentation offload and GRO
in the driver, which needs a second host to measure. **For M3 this makes GSO/GRO
with `[header][block]` pairs the layout to prefer**: it keeps pure blocks and
cuts the per-datagram kernel work, the cost found to dominate the original
(throughput-gap section 4).

**H5. `MSG_ZEROCOPY` does not pay at 1-8 KiB.** Probe on loopback: 4 sends of 1 KiB with `MSG_ZEROCOPY` on a socket
with `SO_ZEROCOPY`; their completion came as one notice (ranges merge) marked
`SO_EE_CODE_ZEROCOPY_COPIED`: the kernel copied anyway, so zero-copy send cannot be
evaluated on loopback, and every loopback benchmark of it measures only the
completion overhead. Not settled
for a real NIC here (needs a second host); the general expectation (page pinning
and a completion per send cost more than copying a few KiB) stands as an
expectation; with GSO trains of 64 KiB it may pay, which M3 would measure.

**H6. AF_XDP / DPDK** (out of M0, note only). An AF_XDP frame is one UMEM chunk
(2 KiB or 4 KiB in aligned mode); the NIC writes Ethernet 14 + IPv4 20 + UDP 8 +
MDP 20 = 62 bytes of headers and then the payload contiguously after the chunk
headroom, so the payload offset is `headroom + 62`, chosen through the headroom
(e.g. a headroom with `headroom + 62` a multiple of 64 or 512). A 1 KiB block fits a 2 KiB chunk; a 4 KiB
payload plus headers does not fit a 4 KiB chunk and needs multi-buffer frames
(the payload then spans chunks). Header-before-aligned-payload in one chunk is
the layout there; 1 KiB blocks fit it best.

## 7. Recommendation (agreed by the owner, Q-010)

1. **Keep `mdp::buffer` and one contiguous copy per message for M0** (Q-002), but
   remove the second receive copy (a move, no layout change; performance-issues
   R-4).
2. **Send side, P5:** two iovecs per datagram, `[header slot][view into the
   shared payload]`; removes the per-transmission copy, no API change.
3. **Receive side, M3:** header array + fixed block pool + block lists, with a
   copybreak threshold for small payloads, a reserve for service datagrams, a block-count limit,
   and `linearize(align)`. It serves every header variant and GRO trains. Block
   alignment: `B` for 1 KiB blocks, page for 4/8 KiB; page-sized blocks only
   matter for NVMe direct I/O efficiency, not for acceptance (H1).
4. **Application header:** c (in the payload) now, it needs nothing from MDP;
   not c-pad (27-101 % overhead). If M3's storage workload shows the extra
   datagram of block-sized commands (c, c2, d) in its numbers, a (runtime third
   iovec, per-context `A`) is the candidate, together with per-block hand-over;
   b only if a measurement shows the runtime size costs something. **This
   differs from the brief's expectation** (padding inside the payload): the
   padding costs a block per command; c2 (trailer) is the cheap way to aligned
   data without protocol change when `A` is small.
5. **Groups (d)** as a later protocol feature, only for commands whose header and
   data have separate lives; not for block traffic, where it doubles the
   per-message cost that dominates today.
6. **Benchmarks of 4/8 KiB blocks** on loopback are labelled as such (H2).

## 8. Ruling

The owner agreed with the proposals of section 7 (O-023), recorded as
[Q-010](../../decisions/Q-010-buffer-layout.md). The PoC keeps one contiguous
copy per message (Q-002); sections 2-5 are built in P5 (send side) and M3.
