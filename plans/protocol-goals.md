# Protocol goals: analysis and planned work

Source: the owner's goals, kept verbatim in [ideas/goals.md](ideas/goals.md)
(R-18); the owner's word "plan all proposed changes and additions" (R-20); the
primary workload, 4 KiB request/response ([Q-013](decisions/Q-013-primary-workload.md), R-19).

This is a plan, not a start: **nothing below starts without the owner's word**.
M0 changes no protocol (R-6, R-7) except where the owner ruled otherwise
(O-037: W-3 and W-9 are in M0); under the general ruling R-22 ("if we can make
some machinery cheaper - do it") cheaper machinery goes into P5 when measured.
Each item is placed as: the M0 measurement that shows the gap (P4 rows), where
it is designed (M1: spec and simulator), where it is built (M0 P2/P5, M2, M3, M5). Ids `W-n` are sticky. The reader's
version of the goals and of the analysis is in the root `README.md`
("Goals", "Where the code stands against the goals").

## 1. Goals against the code

| Goal | What already fits | Gap (from reading the code unless marked measured) | Items |
| --- | --- | --- | --- |
| 1 small independent messages, max rate, reliable | No order between messages; each confirmed and retransmitted on its own; batched `sendmmsg`/`recvmmsg` | Per-message cost (measured, P1a-A2): node-based windows under one mutex per peer (`src/mdp/peer.h:54`), delivered entries repeated 5 times (+39 % when 0), socket-buffer loss of a closed loop without flow control; one sender and one receiver thread per context | W-4, W-5, W-6, W-7, W-11, W-15 |
| 2 loss slows, never stops; retry only lost; deliver what arrived | Only missing messages and blocks are resent; a complete message is delivered at once | Fixed timeout 200 ms, doubling to 12.8 s (`include/mdp/config.h:168`); no early retransmission on a gap; new messages wait once the id span from the oldest unconfirmed reaches `max_enqueued_packets` 65 536 (`src/mdp/peer.cc:198`): at 0.33 M msg/s that is about one timeout, so one message lost repeatedly holds back all later ones for its back-off; no congestion control | W-1, W-2, W-7, W-8 |
| 3 acceptable bytes/s | Blocks of 1, 4, 8 KiB; selective block retransmission | One copy per transmission; no GSO/GRO (probe: 8.7x datagrams/s at 1 KiB on loopback, Q-010) | W-15 |
| 4 message size: 4 MiB at MTU 1500, 64-256 MiB at MTU 9000 | Limits 7.8 / 127.2 / 510.5 MiB for 1 / 4 / 8 KiB blocks | All blocks of a started message go before any later message (`src/mdp/sender_window.h:10-14`, `src/mdp/peer.cc:186-205`): a 4 KiB request queued behind a 256 MiB transfer waits for all of it; reassembly memory bounded only for all peers together (default 4 x the largest message: about 2 GiB at 8 KiB blocks); sender memory counted in messages, not bytes; 256 MiB needs 8 KiB blocks | W-3, W-14 |
| 5 messages, not streams | `send`/`receive` of whole messages, `mdp::buffer` payloads | No request/response pairing: the application correlates answers itself (as `mdp_peer reqresp` does) | W-10 |
| 6 clusters: storage, databases | Several contexts per process on different ports; per-peer statistics | Any datagram creates a peer (F-007), no admission; path MTU read, not discovered (W-9 built in P2-S5b: no fragmentation, per-peer error); a 4 KiB I/O plus an application header no longer fits one 4 KiB block; one peer pair is one context, one core per direction | W-9, W-11, W-12, W-13 |

## 2. Work items

### Changes to what exists

**W-1 In-flight limit independent of the oldest unconfirmed message** (goal 2).
Today the sender stops starting messages when last sent − watermark reaches
`max_enqueued_packets`; the receiver needs that span to suppress duplicates.
Proposal: the sender announces its watermark **with an exception list** (ids
below the newest settled one that are still pending); the receiver forgets
everything at or below the watermark except the listed ids, so its state is
bounded by the exceptions plus what is in flight; the sender's limit counts
messages (and bytes, W-14) in flight, so later messages keep flowing while one
is stuck. M0: P4-S4 loss rows read stalls in the time series; P4-S7 adds a row
that holds back one message with the packet filter (O-002) for a given time.
Designed M1 (wire, simulator: the receiver never takes a duplicate for new),
built M2. Proven by invariance: the delivered set with one message held back
equals the set without; the others' rate is unchanged within the noise.

**W-2 Timeout from the measured round trip; early retransmission on a gap**
(goals 1, 2). Proposal: per-peer smoothed round trip and variance from
confirmations of messages sent once (Karn's rule); timeout = smoothed + 4 x
variance, with a configured floor and cap and a bounded back-off. The receiver
reports missing ids and blocks once later ones have arrived and a reorder
allowance passed (a gap entry); the sender resends them at once, once per
round trip. Roadmap M2 (WP2.3 NACK); performance-issues P-2. M0: P4-S4 records
where the fixed timeout dominates. Designed M1, built M2. Proven by: same
delivered set; spurious retransmission share at 0 % loss not above today's;
recovery of a single loss near one round trip (P4-S7 method).

**W-3 Small messages not queued behind large ones** (goals 1, 4). Proposal: the
sender schedules between messages instead of finishing one before the next:
shortest remaining first (Homa's choice) or round robin between one-block and
multi-block messages with a byte quantum; priority classes later (M5,
WP3.8). No wire change. M0: Q-013's mixed row (4 KiB request/response with a
64 / 256 MiB transfer on the same pair), round trip p99 with and without the
transfer. **In M0** (O-037 ruled, R-23): a P5 candidate, judged on that row;
priority classes stay M5. Proven by: delivered set and payloads
identical under any schedule; only times change.

**W-4 One confirmation per message** (goal 1). **Ruled** (R-24, O-036):
"received_by_peer is delivered"; recorded as
[Q-014](decisions/Q-014-delivered-is-received.md). MDP confirms when the
message is in the application's memory (the library runs in its process), so
the second confirmation (the application took it) is removed: entry `0x08`, its
5 repeats over 6.2 s, the sender's awaiting records for up to 60 s,
`delivered_repeats`, `delivery_timeout`, the `delivered_by_peer` event; the
remaining event and state are named `delivered`. The repeats alone cost 39 %
(P1a-A2). Built in P5 as one candidate, measured on the Q-013 workload. Proven
by: the set the sender sees confirmed equals the set the receiving application
gets, under shuffled, duplicated and dropped packets.

**W-5 Range entries in confirmations** (goal 1). (first id, count) for runs of
consecutive ids instead of one 8-byte entry each (performance-issues P-4). M0:
P4-S3 Q-013 rows report confirmation bytes per request. Designed M1, built M2;
a P5 candidate under R-22 if the confirmation cost stays high after W-4. Proven by: a property test that ranges and single entries settle the
same set for any shuffled, duplicated or dropped confirmation stream.

**W-6 Per-message cost of the implementation** (goal 1). As planned:
P5 (performance-issues S-1, R-1, R-6, O-032: cheaper structures, shorter or
split per-peer lock, measured one at a time, R-5); structural parts (hand-off
queues, peer sharding) M3 and M5.

### Additions

**W-7 Flow control** (goals 1, 2, 6). The receiver advertises credit in its
confirmations (free delivery-queue slots, reassembly room, socket-buffer
headroom); the sender keeps in flight at most the credit. For N:1 incast
(many storage nodes answering one client) a receiver-driven form (grants, as in
Homa or NDP) is weighed against a window in M1. Roadmap M2 (WP3.1-3.2),
open question `no-flow-control`. M0: P4-S3 and S6 rows report receiver socket
drops per request at high `--outstanding` and N:1. Proven by: same delivered
set; receiver socket drops near zero without netem loss.

**W-8 Congestion control** (goal 2). Sending rate reacts to congestion
(loss pattern and delay), without treating random loss as congestion so
that loss lowers throughput instead of stopping it. Out of M0 (R-7); M2
(WP3.5 on). M0: P4-S4 and S6 (N:N) describe the behaviour without it.

**W-9 A datagram larger than the MTU is an error** (goals 1, 6). Owner's
ruling R-23 (O-037): "datagram larger than MTU is not a warning, it is error".
Don't-fragment socket, the MTU checked per peer before data is sent, `EMSGSIZE`
a per-peer error (today it would fail the whole instance). **In M0: stage
P2-S5b** (`m0-poc/p2-metrics/s5b-mtu-guard.md`), so that no P3/P4 run
fragments. Path-MTU discovery that adapts (probing) stays M2 (WP1.12).
Built in P2-S5b: `docs/api.md`, "Datagram size and the MTU"; the choices taken are O-051..O-053.

**W-10 Request/response in the API** (goals 5, 6). `send` a request, answer it
with `reply(request, payload)`; the answer carries the request's id; the
requester receives the answer matched to its request, or an expiry event. M2 (WP7). M0: `mdp_peer
reqresp` does this at application level (`ref_seq`), the baseline it is
compared with.

**W-11 Lanes: several contexts per node** (goals 1, 6). One context per core on
its own port, pinned; a helper maps a key (block or object id) to a lane. No
protocol change. M0: P4-S6 runs N `mdp_peer` pairs side by side (one context
each) for the scaling curve. Helper in M2 (API) or M5 (WP6).

**W-12 Application header as a third iovec** (goals 1, 6). Q-010 item 4,
variant a: a 4 KiB I/O with its header stays one datagram at MTU 9000. M0:
measurable today, P4 rows with `--size` 4096 against 4096 + 64 (one datagram
against two). M3.

**W-13 Peer admission** (goal 6). Modes: open (today), connect-only (peers the
application named), allow-list of addresses. F-007. M2 (sessions, WP1.5);
authentication WP11 later.

**W-14 Memory bounds for large messages** (goals 4, 6). A per-peer share of
`max_reassembly_bytes`; sender memory in bytes (open question
`sender-memory-bytes`); the receive block pool (Q-010 item 3). Limits M2, pool
M3. M0: P4-S5 overload memory verdict and P4-S3 rows at 64 and 256 MiB.

**W-15 Bytes per second and packet rate from the datapath** (goals 1, 3). No
per-transmission copy (Q-010 item 2, P5); GSO/GRO trains of `[header][block]`
pairs (Q-010 item 3, M3).

**W-17 Stop sequence** (goals 2, 6). The owner's idea
([ideas/stop-sequence.md](ideas/stop-sequence.md)): first stop confirming new
peers and new message ids, finish what was already seen, stop reading and close
the socket, wait until the application has taken every message, drop the rest
at the timeout. It keeps Q-014's promise at shutdown. **In M0: stage P2-S5c**
(`m0-poc/p2-metrics/s5c-stop-sequence.md`); its open points (closing notice,
linger for the last confirmations, two timeouts) are ruled (O-038, R-25).
Built in P2-S5c: `docs/api.md`, "Stopping"; design and worked sequences in `m0-poc/open_questions/stop-sequence-design.md`; the choices taken are O-054..O-056. The second (delivered) confirmation stays until P5 (W-4).

**W-16 Measurement of the primary workload** (all goals). Q-013 written into
the P2, P3, P4 and P6 briefs (done with this plan).

## 3. Order

- **M0** (each phase on the owner's word): W-9 and W-17 in P2 (stages S5b and
  S5c, before any benchmark); W-16 in P2-P4; in P5 W-4 (Q-014), W-6, the copy
  part of W-15, W-3 (R-22).
- **M1, one wire revision**: W-1 (exceptions), W-2 (gap entry), W-5, W-7
  (credit), W-10 (answer id), so the format changes once (W-4, built in P5,
  only removes an entry type; W-17 adds the closing notice); the simulator reproduces each M0 gap before the
  fix.
- **M2**: W-2, then W-1, then W-7, then W-8 (each needs the one before:
  round trip, then a bounded in-flight count, then credit); W-5, W-9 discovery,
  W-10, W-11 helper, W-13, W-14 limits.
- **M3**: W-12, W-14 pool, W-15 GSO/GRO. **M5**: W-6 structural, W-11 per core.

Targets (IOPS, p99 under loss) are not set here: the owner sets them from
P6's numbers of the Q-013 workload.
