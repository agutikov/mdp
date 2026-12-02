# Q-010 — Buffer layout: header and payload iovecs, application headers

**Decision.** The owner's ruling for O-023: "I agree with proposals", i.e. the
recommendation of section 7 of
[buffer-layout.md](../m0-poc/open_questions/buffer-layout.md) (P1a-A6) is the
plan:

1. **M0 keeps one contiguous copy per message** (`mdp::buffer`, Q-002). The
   second receive copy is gone (`receive()` moves the payload, P1a-A2).
2. **P5: two iovecs per sent datagram**, `[header slot][view into the shared
   payload]`, removing the per-transmission copy; no API change.
3. **M3: receive into a header array plus a fixed block pool**, a message is a
   list of block views in block-index order; a copy below a threshold for small
   payloads, a reserve so service datagrams can always be read, a limit in blocks
   instead of messages, `linearize(align)` for contiguity. Block alignment: the
   block size for 1 KiB blocks, the page for 4 and 8 KiB. UDP GSO/GRO with
   `[header][block]` iovec pairs is the layout to prefer.
4. **Application header: in the payload** now (variant c, nothing needed from
   MDP); no padding to a block (27-101 % overhead on a 4 KiB command); the
   trailer form (c2) where data must be aligned without protocol change; a
   **runtime third iovec** (variant a, per-context size) is the M3 candidate if
   the storage workload shows the extra datagram of block-sized commands; the
   compile-time form (b) only if a measurement shows the runtime size costs
   something.
5. **Message groups** (one command as several ordered messages, variant d) are a
   later protocol feature, for commands whose header and data have separate
   lives; not for block traffic.
6. **Benchmarks of 4 and 8 KiB blocks on loopback are labelled loopback-only**
   (no fragmentation at MTU 65536).

**Evidence.** The note's sections 3-6 and the probes under
`tools/probe_buffer_layout/` (output `build/probe_buffer_layout/result.txt`).

**Applies to.** P5 (item 2), M3 (items 3-4), the protocol roadmap (item 5),
every benchmark (item 6). Nothing of items 2-5 is built in M0.
