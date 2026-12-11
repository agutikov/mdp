# Wire protocol

Describes the datagrams the library sends and accepts today. One UDP datagram
is one protocol packet. All multi-byte fields are in network byte order.

## Header (20 bytes)

| Bytes | Field |
| --- | --- |
| 0-7 | flags (top byte) and message id (low 56 bits); in a confirmation, the incarnation of the receiver's run it answers (0: none) |
| 8-11 | size: payload bytes that follow the header; for a block of a larger message, the size of the whole message |
| 12-15 | block sequence number (0 in a single-packet message) |
| 16-19 | CRC-32C of bytes 0-15 followed by the payload; 0 when `checksum=off` (the default) |

The checksum is CRC-32C (Castagnoli, as iSCSI: reflected polynomial
`0x82F63B78`, initial and final xor `0xFFFFFFFF`), computed over the header
without the checksum field and the payload, so it needs no field after the
payload. Processors with the instruction (SSE4.2 on x86-64, the CRC extension on
Arm) use it; others use a portable routine with the same result. A receiver with
`checksum=crc32c` drops, and counts as `malformed_checksum`, a datagram whose
field does not match, including one from a sender with the checksum off (it
writes 0): both ends of a link use the same setting. Message ids to one peer are 1, 2, 3, ...; ids above 2^53 are
not produced and not accepted.

## Size model

Every datagram is at most `20 + block` bytes, where the block size is a
per-instance setting, `block_size`: 1 KiB, 4 KiB or 8 KiB. A receiver posts
identical buffers for data and confirmations before it knows which a datagram
is, so a confirmation fits the same `20 + block` bytes as a data packet. The
bitmap of an incomplete message is one confirmation entry (below), which must fit
one datagram; that bounds the message size:

| Block | Datagram | Bitmap of the largest message | Blocks | Largest message |
| --- | --- | --- | --- | --- |
| 1 KiB | 1044 | 1000 bytes | 8 000 | 8 192 000 bytes (7.8 MiB) |
| 4 KiB | 4116 | 4072 bytes | 32 576 | 133 431 296 bytes (127.2 MiB) |
| 8 KiB | 8212 | 8168 bytes | 65 344 | 535 298 048 bytes (510.5 MiB) |

The bitmap has `block - 24` bytes: the datagram is the 20-byte header, the
8-byte watermark word, the 8-byte incarnation word, the 8-byte id word of the
entry and the bitmap. The largest message is `8 * (block - 24) * block` bytes; `max_message_size` may be
set lower and defaults to it, and `memory_limit` lowers it when it cannot hold a
message that large ([memory.md](memory.md)). The network MTU has to be at least
`20 + block + 28` (IPv4 and UDP headers): 1 KiB blocks fit an MTU of 1500, 4 KiB
and 8 KiB blocks need 9000 (at least 1072, 4144 and 8240 bytes). IP never
fragments a datagram: one lost fragment would lose the whole datagram, and
reassembly can join fragments of different datagrams, which the UDP checksum can
miss. The socket forbids fragmentation, the MTU is read per peer before data goes
to it, and a datagram that does not fit is an error that ends the messages to that
peer, not a warning ([docs/api.md](api.md), "Datagram size and the MTU"). Both peers must use the same block size; the
protocol does not negotiate it, and a datagram longer than the receiver's
`20 + block` arrives truncated and is dropped as malformed.

## Packet kinds

- **Data**: flags 0, payload is the message when it fits one block (1 to
  `block_size` bytes; an empty message is not part of the protocol).
- **Block**: flags `0x20` (multipart), a message of `n` bytes that does not fit
  one block. With `p = block_size` the message is `ceil(n / p)` blocks; block
  `b` is a datagram with the message id, size field `n`, block sequence number
  `b` and the payload: message bytes `[b*p, min((b+1)*p, n))`. Every block but
  the last has exactly `p` bytes; the last one has the rest and is not padded.
  The receiver derives the block count `ceil(n / p)`, where a block goes
  (`b*p`) and the length of the last block (`n - (count - 1) * p`) from the
  header and its own block size. An example: 5000 bytes at 1 KiB blocks are 5
  datagrams, four of 1044 bytes and one of 20 + 904.
- **Service**: flag `0x80`; the low four bits are the type. Type 1 is the
  confirmation, type 2 the closing notice; a service packet of another type is
  counted as `other` and ignored.
- **Confirmation**: payload is a watermark word, an incarnation word, then
  entries (a packet with only the two words is a heartbeat). The incarnation
  word is the sender's incarnation (below). The watermark word is the
  sender's complete-confirmed id: every message to the receiver of the packet
  up to that id is settled. An entry starts with a word that has its type in the
  top byte and the message id in the low 56 bits: `0x40` the message (all of it,
  all its blocks) is held by the receiver: the one confirmation of a message, at
  which the sender ends it (the event `delivered`: the message is in the peer's
  application memory and the sender may release its buffer; no datagram says that
  the application took it, though a receiver whose application is far behind sends
  this entry later: "Pacing and repair"), `0x20` some blocks of a larger message are
  present. Any other type is malformed. The blocks entry is the id
  word followed by the bitmap of all blocks of the message, from block 0 (bit `i`
  of byte `j` is block `8j + i`; `ceil(blocks / 64)` words, so the length is a
  multiple of 8 bytes; bits from the block count on are zero). The entry has no
  length or window field: the reader knows the block count from the message it
  sent. A datagram may carry several entries; a sender of confirmations puts the
  one-word entries first. The reader of a blocks entry for a message it does not
  have pending cannot size it and stops there: the entries after it in that
  datagram are not read (counted as one ignored confirmation entry; everything
  still wanted is reported again). The sender ORs what it learns; a message is
  complete when all its blocks are confirmed or a `0x40` entry arrives.

- **Closing notice**: payload is the sender's incarnation word, then zero or more
  words that have `0x04` (refused) in the top byte and a message id below. The
  header id field names the incarnation of the receiver's run it addresses, as in a
  confirmation. A sender that is stopping sends it (see Stopping); a datagram of
  another shape is malformed.

## Stopping

A context that is told to stop with a timeout does not just go silent: that would
make a sender retry into a closed socket until its retry limit and report a
timeout, an unknown outcome, for messages that may be delivered, and would let a
confirmation lost on the last round end a delivered message as timed out. The
sequence:

1. The stopping context refuses what is new and finishes what it has seen. A
   datagram from an address with no peer record gets no record and no reply. A
   data datagram with a message id it has not seen (or the first block of a message
   it has not begun) is not stored and not confirmed; its id is kept as *refused*.
   Everything already seen goes on as before. It sends a closing notice to each
   peer at once, again at every `peer_heartbeat_delay` (the notice tells the peer the
   context is stopping, also when it names nothing) and when an id is refused, until
   the peer's watermark passes the id. A peer that reads the notice marks the sender
   as closing: the messages the notice names end as refused (the sender could not
   know from "closing" alone which of its unconfirmed messages the other side never
   saw, so the notice names them), the messages it still has queued for it end the
   same way without being sent, and every advance of its own watermark is announced
   at once.
2. When nothing is incomplete, nothing owed is pending, every peer's watermark has
   passed every id confirmed or refused to it and a closing notice to every peer has
   been sent, or when the network budget is spent, the stopping context stops reading
   and closes the socket. The notice is not confirmed and a lost one is not waited
   for.
3. It waits until the application has taken every message queued for it, up to the
   application budget, then drops the rest, counted and logged.

Examples (the test `stop_sequence` runs them). *A refused id:*
peer B has sent ids 1, 2, 3 (confirmed, in the stopping context A's queue) and id 4
is on its way; B has id 5 queued. A starts to stop and sends the notice (no ids) and
a heartbeat. B ends 5 as refused, unsent. Id 4 reaches A: not seen, refused, the
next notice names 4; B ends 4 as refused, its watermark becomes 5 and B announces it.
A's confirmed ids 1 to 3 and refused id 4 are passed: A closes the socket. B saw
1, 2, 3 delivered and 4, 5 refused; A's application gets 1, 2 and 3. *A lost
confirmation:* A has confirmed id 1 and the datagram was lost. A starts to stop: the
confirmation is not passed by B's watermark, so A keeps the socket open and repeats
it; B has it, its watermark becomes 1, A closes. Without the wait, A would close at
once and B would send id 1 into the void and report a timeout after its retry limit,
though A's application has the message.

A message sent to the stopped context after the socket closed is given
up at its sender after its retry limit.

## Incarnations

Every run of an instance has an incarnation: a 56-bit value, never 0, made of
the start time in milliseconds since the epoch (high 42 bits) and the low 14
bits of the process id, so that a later start is greater and two runs started in
the same millisecond differ by the process. It is announced in the incarnation
word of every confirmation, heartbeats included. The header of a confirmation
also names, in its id field, the incarnation of the receiver's run that the
sender answers: the one it knows for that address, or 0 when it knows none.

A heartbeat is the hello (a closing notice carries the incarnation too and is read by the same rules): a peer record that exists announces the instance's
incarnation at once and again every `peer_heartbeat_delay`, and replies at once
to a confirmation that came from a run it did not know, or that did not answer its
own incarnation.

Rules of the receiver of a confirmation, per remote address:

| Incarnation word | Rule |
| --- | --- |
| address not known yet, or no incarnation known | adopt it, nothing restarts |
| equal to the known one | nothing |
| greater | the peer started a new run: what was received from the old run (watermark, confirmed entries, incomplete messages) is dropped; messages to it that were pending end as `peer_restarted` (outcome unknown); message ids to it continue; the record, its id and its counters stay |
| smaller | a late datagram of an older run, or a clock that stepped back: the datagram is dropped whole and counted (`stale_incarnation`, warned) |

The watermark and the entries of a confirmation count only when its answered
incarnation (header id field) is the receiver's current one, so entries that the
peer still repeats for an earlier run of the receiver are never taken for the
current run's messages. A confirmation that answers none, or another run, tells the
receiver that the peer does not know its incarnation yet: nothing else of it counts.

A message waits in the sender's queue until the peer has answered the sender's
incarnation (a datagram with the sender's current incarnation in its header id
field has arrived). Only then is data put on the wire, so data of a new run never
meets the state of the old one at a receiver that has not yet recognised the new
run. A queued message that has waited as long as a sent one needs to run out of
retransmissions ends as `timeout`, never sent.

Data datagrams carry no incarnation: a datagram of the old run that is still on its
way when the new run is recognised is taken as the new run's. Where the clock of a
restarted instance stepped back far enough that its new incarnation is smaller than
the old run's, the new run is not recognised: its confirmations are dropped as of an
older run, its data is dropped as stale, and what the receiver holds for the old run
goes only by eviction (`peer_heartbeat_timeout`); nothing is claimed meanwhile, and
the sender never takes the old run's repeated entries for its own.

## Reliability and the packet filter

A data packet is retransmitted with exponential back-off until its confirmation arrives; a received message is confirmed until the watermark passes it. `config::filter` (see `mdp/filter.h`) can drop, duplicate and delay datagrams in tests.

## Pacing and repair

Five rules say when a datagram is sent, none of them what it holds; each is turned
off by 0 in its key, and no end needs to know the other end's settings.

**A limit in flight** (`max_datagrams_in_flight`, 2048, per peer). A datagram is in
flight from its first transmission until it is confirmed: a message of one datagram
until its entry, a block until a report or the message's entry. A first transmission
waits for a free place and its message stays queued; retransmissions are of
datagrams already counted. When fewer places are free than a round's datagrams, the
blocks keep `block_share_percent` of the free ones, so with one free place at a time
a queued message and a block take turns. Behind a peer that stops confirming, a
queued message would follow one limit at a time, each after the retransmissions of
the one before; instead, once nothing of the peer was confirmed for the time the
retransmissions of a message take, a queued message that has waited as long ends as
`timeout`, never sent. Example: limit 4, ten messages to a peer that has died, 200 ms
first timeout, 10 retries: 1 to 4 are retransmitted and all ten end after 76.6 s.

**The watermark by count** (`watermark_announce_ids`, 1024). A heartbeat goes when
the watermark has advanced that far past the last one sent to the peer and no
confirmation datagram carries it, so the receiver's records of confirmed ids stay
few at any rate.

**Early retransmission** (`early_retransmission_distance`, 64). When a confirmation
shows a message that many ids after a pending message of one datagram, the pending
one is sent again at once, without waiting for its timer; inside a message of many
blocks, a block likewise when a report shows a block that many numbers later. Each
is looked at once; its timer and its count of retries stay as they were, so a
`timeout` comes no sooner. A datagram that was only late by more than the distance
arrives twice and the second is dropped. Example, distance 2, ids 1 to 6, id 2 lost:
the confirmation of 4 sends 2 again; if that copy is lost too, the timer sends it.

**Confirmations held** (`confirmation_hold_percent`, 50). While more than that share
of `max_rx_queue` messages wait for `receive()`, the entries of received messages
are not sent; heartbeats, watermarks, block reports and closing notices are. A
sender with a limit in flight stops when its places are taken, so the queue holds at
most the share plus one limit per sender and nothing is dropped; the held entries
go when `receive()` has brought the queue back. The sender's timers still run: an
application that takes longer than the first timeout to catch up is sent duplicates
(dropped, not answered), and one that takes nothing for the retransmissions' whole
time makes the sender report `timeout` for messages that are later delivered. With
more senders than the room above the share can hold, messages are dropped
unconfirmed when the queue is full. A context that is stopping holds nothing.

**Reports by count** (`blocks_per_progress_report`, 256). Beside the report at most
once per `peer_heartbeat_delay` (below), one goes at once when that many new blocks
of a message have arrived since the last: without it a limit in flight would move a
large message one limit per delay. The count is never more than half of the
receiver's own limit in flight (when that is not 0), so that ends configured alike
report within the limit; no packet says what the sender's limit is, so a sender
whose limit is below the receiver's count is in that case.

## Validation

A datagram is dropped, counted under exactly one reason and never read beyond
the bytes received when: it is shorter than the header (`short_header`); its
declared size exceeds the bytes received or the kernel truncated it
(`size_exceeds_datagram`); its checksum does not match, with `checksum=crc32c`
(`checksum`); its flags are not one of the legal forms above, or a reserved
field is set (`flags`); a data message has id 0 or above 2^53, or an entry or
the watermark does (`id`); a data message is empty (`empty_message`); a
confirmation payload is not a whole number of words, or is shorter than the
watermark and incarnation words (`confirmation_size`); the incarnation word is 0 or has
bits above the 56th (`flags`).
A single-packet data message longer than `block_size` and a confirmation longer
than `block_size` are dropped as `size_exceeds_datagram` and `confirmation_size`.
A block datagram is also malformed (`block`) when the message it announces fits
one block, its block number is not below `ceil(size / block_size)`, or its payload
is not `block_size` bytes (the last block: the rest of the message). A blocks
entry is malformed (`block`, found when the entries are read) when its bitmap does
not fit the datagram or has bits set from the block count on. A dropped datagram is
not confirmed.

## Large messages

Selective retransmission: every block has its own timer (the same back-off as a
single packet, starting when the block is sent); a block present in the receiver's
bitmap is never sent again, one that is not is sent again when its timer
expires or early ("Pacing and repair"). After `retransmission_retry_limit` retransmissions of one block the
message is given up (`timeout`, outcome unknown). The message stays pending, and
holds the watermark back, until every block is confirmed.

The sender prepares service datagrams (confirmations, heartbeats) of all peers
before data in every round of sends, and sends at most
`max_data_datagrams_per_peer` (62) data datagrams per peer per round
(retransmissions first, then queued messages in order of their ids and the blocks
of the larger messages already started), so a large message cannot starve
confirmations. A message of one datagram is not sent after every block of a large
one: while a message waits in the queue and blocks wait to be sent, the blocks keep
`block_share_percent` (50) percent of the datagrams of the round for the peer
and the queued messages are started with the rest. A message queued behind a large
one is therefore sent in the next round, whatever the size of the large one, and
the large one gets at least that share of every round, however many small messages
wait. Ids are started in order, so a larger message queued behind another is
started (nothing is sent for it) when a message of one datagram waits behind it.
Messages are not ordered among themselves (the receiver delivers each when it is
complete), and the watermark stays below the large message until all its blocks are
confirmed; the messages after it are confirmed one by one, and
`max_enqueued_packets` bounds how many ids may be sent beyond it.

The receiver takes all the blocks of a message from its reassembly pool when the
first one arrives, keeps the bitmap of those present, and reports its progress (the whole
bitmap, one entry) at most once per `peer_heartbeat_delay` per message and after
every `blocks_per_progress_report` new blocks. Blocks dropped for a limit keep
their places in the sender's limit in flight until they are admitted or given up, so
the sender's other messages to this receiver can wait with them. Before
any block is taken the announced size is compared with `max_message_size`
(and so with the largest the block size carries), and the number and total memory
of the incomplete messages (all peers together) with `max_incomplete_messages`
and `max_reassembly_bytes`; blocks over a limit are dropped **unconfirmed** (the
sender retransmits and is admitted when room appears) and counted. A block whose
message size disagrees with the earlier blocks of its message is dropped and
counted. `max_reassembly_bytes` defaults to four times the largest message size
in effect, and is lowered to a sixteenth of `memory_limit` when that is less; a
message for which the pool of that size has no blocks is dropped the same way.
An incomplete message that got no new block for `reassembly_timeout` is
released; the sender's retransmission starts it again, but blocks the sender
already counts as confirmed are not sent again, so the message then ends as
`timeout` at the sender (not delivered). Keep the timeout above
$2^{d}$ times `packet_retransmission_timeout`, $d$ = `max_backoff_doublings` (64
times at its default 6; the library warns at start otherwise). When
the delivery queue is full at the last block, that block is not recorded and not
confirmed.

Both ends must use the same `block_size`: a datagram larger than the receiver's
is truncated by the kernel and dropped as malformed, and blocks of another size
are dropped as malformed.
