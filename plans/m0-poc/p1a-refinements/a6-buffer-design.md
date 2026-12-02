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

## Exit criteria

`../open_questions/buffer-layout.md` with diagrams as source + rendered files
(hash-stamped) or tables of byte offsets (no ASCII art), the comparison table, the
recommendation, and the owner's ruling recorded (O-023).
