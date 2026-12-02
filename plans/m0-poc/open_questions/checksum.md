# Checksum: what it protects, what it costs (P1a-A5, O-022)

Question (ledger O-022): keep, narrow or remove the datagram checksum, given the
owner's layout rule (R-17): header iovec plus pure payload iovec, **no tail
field, no checksum at the end**. The default taken in the owner's absence (stands
until revised): a checksum **field in the header**, default **off** on
loopback and benchmarks, **CRC-32C** with hardware support, covering the header
without the field plus the payload, computed over the two iovecs. Applied in
[Q-009](../../decisions/Q-009-checksum.md). The question is reopened with the
measured cost below.

## 1. What UDP's own checksum does and does not do

- It is the 16-bit ones'-complement sum of the pseudo-header, UDP header and
  data. It cannot see: swapped 16-bit words, two errors that cancel, a zeroed
  or moved segment (a sum of zero words is the same as a shorter sum), insertion
  or removal of zero words. A random corruption passes it with probability
  about 2^-16, and real corruption is not random (it clusters in words).
- In IPv4 a transmitted checksum of 0 means "none": a sender may skip it and
  nothing downstream complains. (IPv6 forbids it.)
- On **loopback** the kernel does not compute it for the sender, and the receiver
  does not verify it (the packet is marked as checksum-complete/partial and
  never touches a wire). A benchmark or test over `127.0.0.1` therefore has
  **no** integrity check at all below the application; this is kernel
  behaviour stated from its documentation, not something measured in this stage.
- With NIC offload (receive checksum offload, GRO) the host trusts the NIC's
  verdict. Damage **after** the NIC verified (DMA, PCIe, memory, a buggy driver
  or GRO merge) is not caught by anything in the kernel path.
- It protects **each datagram separately** and says nothing about the message
  built from several datagrams.
- Not protected by UDP, either: a wrong source address or port (the header
  names the peer, but nothing proves it), a datagram delivered to the wrong
  process or duplicated by the network.

## 2. What an MDP-level check adds

1. **Damage not covered above**: loopback, offload gaps, a 16-bit sum's blind
   spots. A CRC-32C detects every burst of up to 32 bits and, from the literature on
   the Castagnoli polynomial (not tested here), every error of 1 to 3 bits at
   these lengths (a datagram is at most 8 KiB plus the header); a random error
   passes with probability about 2^-32.
2. **The header drives the state machine** (flags, id, size, block number,
   incarnation answered in a confirmation). One flipped bit there is a wrong
   action, not just a bad payload: a data packet taken as a confirmation, a
   block placed in another slot, a confirmation of an id nobody sent, a false
   restart. A header-only check is cheap (16 bytes) and covers exactly that.
   `wire::parse` validates ranges and lengths regardless of the checksum, which
   catches many flips, but not one that gives another legal value (a changed id
   bit, a block number still in range).
3. **The payload of each datagram**: the application's data. With the checksum
   off, corrupted payload bytes are delivered; the library cannot know.
4. **The reassembled message** (an end-to-end check): the datagrams of a message
   each pass their own check, so a per-block checksum adds nothing against the
   network *per block*, but a check over the whole message would also catch
   reassembly mistakes (a block placed in the wrong slot, a stale block of a
   previous message with a reused id, a duplicate overwriting). Such a check
   belongs in the first block or the completion confirmation, not in every
   block, and it is a separate decision. **Not implemented**: the receiver's
   reassembly is held to its oracles by tests (`tests/test_reassembly.cc`,
   `tests/test_blocks.cc`), and the peer's own payload CRC (`docs/peer.md`) is an
   end-to-end check for the benchmark.

| Coverage | Bytes summed | Detects | Misses |
| --- | --- | --- | --- |
| none (default) | 0 | nothing | everything the path does |
| header only | 16 | state-machine damage | payload damage |
| header + payload (applied) | 16 + payload | all of the datagram | cross-datagram errors (reassembly, stale blocks) |
| per message, end to end | whole message | reassembly mistakes, reordering bugs | would still need the per-datagram check for early drop |

The applied choice is header + payload in one pass (the field sits in the
header, the sender runs the algorithm over the two iovecs, the receiver over
header-without-field and the rest of the datagram). A header-only mode was
not added: it would be a second setting for a saving of the payload pass only,
and the measurements below say the payload pass of CRC-32C with the instruction
is small against the copy and the system call it travels with.

## 3. Cost: microbenchmark

`tools/bench_checksum/run.sh [cpu]` builds `bench_checksum.cc` with `-O2
-DNDEBUG` (no `-march`: the instruction is chosen at run time, as in the
library) together with the library's `src/mdp/wire.cc`, pins the process to one
core, spins one second to leave the idle frequency, prints the machine state,
checks that all CRC routines agree, then times 64 distinct packets in rotation
(a few hundred KiB, L2-resident), best of 7 rounds. "Header" is the 16 covered
bytes (the 4-byte field itself is not summed; the datagram header is 20). The
full output of the run below is `tools/bench_checksum/result.txt`.

**State of the machine (stated, not changed).** Intel Core i9-14900HX, SSE4.2
present. **Governor `powersave`** (driver `intel_pstate`, energy preference
`balance_performance`), turbo allowed, min/max 0.8 / 5.6 GHz; the core was at
3.8 GHz after the warm-up spin, not at its maximum. Pinned to cpu 2 (a P-core
thread; cpus 0-15 are P-core threads, 16-31 E-cores). The machine was not idle
(load average about 2 from other processes). **So the numbers are labelled
"powersave, 3.8 GHz, loaded host": orientation, not benchmark-grade.** Three
runs agreed within about 3 % in every row. For a benchmark-grade run the owner
would set the governor to `performance` (commands, not run here):

```
sudo cpupower frequency-set -g performance      # or: echo performance | sudo tee /sys/devices/system/cpu/cpu2/cpufreq/scaling_governor
tools/bench_checksum/run.sh 2
sudo cpupower frequency-set -g powersave        # restore
```

"TSC cycles" are ticks of the constant 2.42 GHz reference counter, not core
cycles (at 3.8 GHz a core cycle is about 0.64 of a TSC tick). Packets per
second per core is 1e9 / ns per packet.

| Algorithm | payload 1 KiB: GB/s, ns, TSC cyc | 4 KiB | 8 KiB |
| --- | --- | --- | --- |
| CRC-32 IEEE, bytewise table (the previous implementation) | 0.48, 2170, 5250 | 0.47, 8700, 21050 | 0.47, 17400, 42100 |
| CRC-32C software (slice-by-8, the portable fallback) | 2.02, 515, 1245 | 1.97, 2080, 5040 | 1.96, 4180, 10110 |
| **CRC-32C, SSE4.2 instruction (library, applied)** | 18.4, 57, 137 | 11.9, 346, 838 | 10.9, 750, 1815 |
| xxHash3-64, streaming over the two buffers | 12.4, 84, 204 | 19.0, 216, 523 | 20.3, 404, 977 |
| xxHash3-64, one call over the payload only (not a two-iovec use) | 22.3, 47, 113 | 22.4, 183, 443 | 19.9, 412, 997 |
| xxHash64, streaming over the two buffers | 13.2, 79, 191 | 14.5, 284, 687 | 14.7, 558, 1350 |
| memcpy of header + payload (reference) | 95, 11, 26 | 110, 37, 90 | 84, 98, 237 |

Reading the numbers:

- The checksum the library had was the slowest thing in the table: **0.47 GB/s
  per core**, i.e. about 3.8 Gbit/s on each of the sender and the receiver
  thread. It was computed on both ends by default. Software CRC-32C with
  slice-by-8 is four times faster; the instruction is 23 times faster at 8 KiB
  (10.9 GB/s, about 87 Gbit/s per core) and 38 times at 1 KiB.
- The 1 KiB figure for the instruction (18 GB/s) is above the instruction's
  dependent-chain limit because successive packets are independent and the core
  overlaps their ends; the 8 KiB rate (10.9 GB/s) is the single-chain rate.
  Treat 4-8 KiB as the rate to plan with.
- xxHash3 is faster than the single-chain CRC-32C instruction at 4 and 8 KiB
  (about 2x), but it is not a CRC (no burst-error guarantee), its streaming form
  over two buffers has a fixed cost visible at 1 KiB, and it adds a dependency
  (xxHash is installed here as a system package; the library does not use it).
  The CRC could be made as fast with three interleaved instruction streams
  and a carry-less-multiply merge; not done, nothing needs it.
- Against a 4 KiB message at 10 Gbit/s (about 300 000 packets/s) the instruction
  costs about 346 ns x 300 000 = 10 % of a core on each side; the bytewise CRC
  would be 2.6 cores' worth, i.e. a hard per-thread ceiling. At 1 KiB
  and 10 Gbit/s (about 1.2 million packets/s) it is about 7 % of a core.
- A 16-byte header alone costs about 8-9 ns (library) in a call; the header-only
  mode would save the payload pass, which at 4 KiB is 0.3 us per packet.
- Not measured here: the cost in the full stack (cache misses on cold packets,
  the effect on `mdp_peer` throughput). That belongs to the A2 comparison, which
  runs last and can take the setting `checksum=off|crc32c`.

Re-take the numbers: `tools/bench_checksum/run.sh 2`; the table above is
`result.txt` of the committed run.

## 4. Decision and what stays open

Applied (default pending owner review, see Q-009): header field, CRC-32C with the
instruction where present and a software routine with the same result,
default off, header-without-field plus payload. Open for the owner:

- default off also on real networks (it is off everywhere now; the owner's text
  says "off on loopback/benchmarks", which the code cannot tell apart: a
  non-loopback default of `crc32c` would need a per-address rule);
- whether a header-only mode earns its place (this note's measurements say the
  payload pass is cheap with the instruction);
- an end-to-end per-message check (section 2, item 4), as a separate item;
- a sender with the checksum off and a receiver with it on: the receiver drops
  everything (`malformed_checksum`). A rule "field 0 means unchecked" would make
  mixed settings work, but a damaged field of a checksummed datagram that became
  0 would then skip the check; both ends must use the same setting instead.
