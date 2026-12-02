# P2-S5b — A datagram larger than the MTU is an error

**Goal.** The library never lets IP fragment a datagram. When the largest
datagram (header 20 + `block_size`, plus 28 bytes of IPv4 and UDP headers) does
not fit the MTU on the way to a peer, that is an error: reported, counted, and
no data goes to that peer. Owner's ruling R-23 (O-037): "datagram larger than
MTU is not a warning, it is error, we can't proceed delivering corrupted data
when already know it". Work item W-9 of `../../protocol-goals.md`.

Why fragmentation is refused, not tolerated: one lost fragment loses the whole
datagram; at high packet rates IPv4 reassembly can join fragments of different
datagrams (the 16-bit IP id wraps, RFC 4963) and the 16-bit UDP checksum misses
some of them, while MDP's CRC-32C is off by default (Q-009): such a datagram
would be delivered corrupted.

## Work

1. **Don't-fragment mode.** Set `IP_MTU_DISCOVER` = `IP_PMTUDISC_DO` on the
   socket at construction: the kernel never fragments, and a datagram above the
   path MTU it knows fails with `EMSGSIZE` instead.
2. **Check before data is sent.** At construction, when the context listens on
   one address, the MTU of that interface; per peer, at `connect()` and at
   first contact, the MTU of the route to its address (a connected probe
   socket, `getsockopt(IP_MTU)`). Too small: `connect()` fails with a new
   status naming the MTU and the datagram size; a peer that appeared by a
   datagram is refused for data (error logged, counted). Proposed: the error is
   per peer (peers on paths that fit keep working); the whole context fails
   only when its own bound interface is too small.
3. **`EMSGSIZE` while sending** (the path MTU dropped later, ICMP
   "fragmentation needed"): today any `sendmmsg` error other than
   `EAGAIN`/`EINTR`/`ECONNREFUSED` fails the whole instance
   (`src/mdp/sender.cc:374-383`). It becomes a per-peer error: that peer's
   pending messages end with an error event and state, nothing is retried as is,
   nothing is fragmented; other peers are not affected.
4. **Statistics and docs.** Path MTU per peer, a counter of refused datagrams
   and peers, the error in `docs/protocol.md` and `docs/api.md`, the stats
   schema regenerated.
5. **Tests without root.** The size check as a pure function (MTU, block size
   → fits or not) tested on the table of Q-007; the route lookup on loopback
   (MTU 65536: every block size fits); the error path end to end through an
   MTU source that tests can replace (off by default, like the packet filter).
   A network-namespace script with a veth pair at MTU 1500 for the owner to
   run (needs root: written, not run).

## Files in scope

`src/mdp/context.cc`, `src/mdp/sender.cc`, `src/mdp/peer.{h,cc}`,
`include/mdp/config.h`, `include/mdp/messages.h`, `include/mdp/stats.h`
(generators), `docs/`, `tests/`, `tools/env/` (the owner's script).

## Exit criteria

- Unit tests of the check; loopback integration test; the error path covered;
  gate green.
- The owner-run script shows: MTU 1500 with 4 KiB blocks → error at
  `connect()`, no datagram on the wire (kernel counters); 1 KiB blocks → runs.
- No datagram of the library leaves fragmented in any test (don't-fragment mode
  asserted on the socket).

## Sweeps after the last edit

Gate; heavy suite; the owner-run namespace script.
