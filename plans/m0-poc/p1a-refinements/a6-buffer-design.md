# P1a-A6 — Buffer layout: header iovec, payload iovec, application headers (R-17, O-023)

**Goal.** A design note (no code) comparing the owner's variants with worked
byte layouts and costs, so that M3 (zero-copy datapath) is built on a decided
model, and so M0 does not paint itself into a corner.

## Questions to answer, each with a worked example (design before building)

1. **Two iovecs per datagram** — `[MDP header][payload]`, no tail fields
   (checksum lives in the header, A5). Payload is a pure block of 1/4/8 KiB;
   alignment so that a 4 KiB payload can be handed to a block device or SSD
   (alignment of the receive buffer, 4 KiB-aligned payload start requires the
   header iovec to be separate — it is).
2. **Where does an application-level header go?** Compare:
   a. fixed per-port/per-context application header size set at **runtime** in the
      config (one port = one header size) → a third iovec `[MDP][app hdr][data]`
      in every datagram (cost: header bytes repeated per datagram; benefit: every
      block self-describing);
   b. the same decided at **compile time** (template parameter) — faster, less
      flexible;
   c. app headers as *payload* of the message: the real data starts at an offset
      inside the multi-packet message (variant with padding so data starts at an
      iovec boundary → payload alignment for direct I/O);
   d. one application command = **two MDP messages** (header message, data
      message), each possibly multi-packet; requires MDP to deliver message
      *groups* together and in explicit order (a new feature: ordered groups /
      linked messages); N-message generalization.
3. **Receive without reassembly copy**: pool of fixed iovec blocks; the receiver
   returns a **list of iovecs (spans)** per message instead of one contiguous
   buffer — ownership (refcounted blocks, release on consume), what the API looks
   like (`message` = sequence of block views), interaction with out-of-order
   arrival, with the pool limit (back-pressure = drop unconfirmed, as today) and
   with user code that wants contiguity (explicit `linearize()`).
4. **Impact on what exists**: `mdp::buffer` (owning contiguous) stays the PoC
   type; which parts of the API change under each variant; what P5/M3 would
   measure to choose (copies per message, cycles per byte, latency of
   first-byte delivery).
5. **Recommendation** with the cheapest variant that keeps the options open
   (likely: fixed block pool + iovec lists on the receive side, app header
   as part of the payload with optional alignment padding, groups of messages
   as a later protocol feature), marked as a proposal.

## Alignment: what page-aligned payload buys (to be settled with evidence)

Hypotheses to confirm or refute in the note (each with a probe where cheap):

1. **Direct I/O without a user-space copy.** A datagram is scattered by the
   kernel into `[header iov][payload iov]`; if the payload iov is a pool block
   with the alignment the target device wants, `pwrite(O_DIRECT)`/`pwritev`
   can use that very block: one kernel→user copy, none in the library. Probe:
   read `logical_block_size` and `dma_alignment` of the owner's SSD from sysfs and
   test `pwritev(O_DIRECT)` with 1 KiB iovecs at 1 KiB alignment versus 4 KiB
   blocks at 4 KiB alignment (small program under `tools/`, evidence only).
   Probably many devices only need sector alignment (512 B), so sub-page blocks
   in an iovec **list** may suffice and strict page alignment is needed only for
   4Kn devices.
2. **Page-sized payload needs jumbo frames.** 4/8 KiB payload + headers fits one
   packet only at MTU 9000; at 1500 a 4 KiB aligned block would be IP-fragmented
   (loss amplification, reassembly limits) — avoid; use 1 KiB blocks + iovec lists.
3. **A block cannot be placed by index before it arrives.** `recvmmsg` posts
   buffers first; which block arrives is unknown. So either blocks land in pool
   buffers and are handed over as a list, or each block carries its destination
   (application header with LBA/offset in a third iovec) and is processed as an
   independent message. The second removes reassembly entirely for storage-style
   workloads (4 KiB write = one single-packet message, unordered, independent
   reliability).
4. **GSO/GRO conflicts with "pure data" layout.** UDP GSO needs interleaved
   `hdr,data,hdr,data` iovecs cut at `gso_size`; GRO delivers segments
   concatenated with their headers in between. So pure contiguous payload and
   segmentation offload exclude each other on the receive side (one copy or an
   iovec list to separate them). Decide which one M3 prefers.
5. **TX zero-copy (`MSG_ZEROCOPY`) is not worth it at 1–8 KiB** per send (page
   pinning and completion cost); it can pay with GSO aggregating many segments.
6. **AF_XDP/DPDK (out of M0)**: chunks are page-ish; header before an aligned
   payload in the same chunk would be the layout there. Note only.

Third iovec (application header): benefit = self-describing blocks (offset
inside the message or LBA), enabling unordered direct processing; cost = repeated
header bytes per datagram and a per-context fixed size. Multi-message commands
(header message + data message) are only needed for objects larger than the
reasonable single-packet size and need ordered groups from the protocol; they
are not needed for block-style traffic.

## Exit criteria

`../open_questions/buffer-layout.md` with diagrams as source + rendered files
(hash-stamped) or tables of byte offsets (no ASCII art), the comparison table, the
recommendation, and the owner's ruling recorded (O-023).
