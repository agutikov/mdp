#include "sender.h"

#include "block_list.h"
#include "blocks.h"
#include "engine.h"
#include "instance.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "payload_memory.h"
#include "peer.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "wire.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <linux/udp.h>
#include <memory>
#include <netinet/in.h>
#include <span>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace mdp {

namespace {

constexpr size_t percent = 100;
constexpr size_t announcements_behind = 2;  // the watermark of a receiver is that many announcement periods behind at most
constexpr size_t announcements_in_span = 4; // a span that holds fewer ids has no room to keep for them

// Ids by which the sender's watermark moves before the peer is told: the key, or less when the window of the peer holds
// fewer than announcements_in_span of them, so that what the peer's watermark lags behind stays within its window.
[[gnu::noinline]] size_t announce_period(const context::impl& inst)
{
    const size_t key = inst.cfg.watermark_announce_ids;
    return key == 0 ? 0 : std::max<size_t>(1, std::min(key, inst.plan.span / announcements_in_span));
}

// Prepares one datagram slot for a datagram with the header `h` and `payload_len` bytes of payload; returns where the
// caller writes the payload (the checksum is stored just before sending). The payload iovec points there.
std::byte* sstate_prepare_msg(sender_state& sstate,
                              const endpoint& addr,
                              const wire::header& h,
                              uint32_t payload_len,
                              // cppcheck-suppress passedByValue ; the tag is a small trivially copyable struct
                              tx_tag tag)
{
    if (sstate.msg_count >= sstate.datagram_slots) {
        return nullptr;
    }

    if (payload_len > sstate.payload_max_size) {
        return nullptr; // callers cut larger messages into blocks
    }

    const size_t slot = sstate.msg_count;
    struct mmsghdr* msg = &sstate.messages[slot];

    // fill UDP destination address
    // The address belongs to a peer record that sstate.peers keeps until the round has been sent.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): sendmmsg() takes a mutable name it only reads
    msg->msg_hdr.msg_name = const_cast<void*>(static_cast<const void*>(addr.data()));
    msg->msg_hdr.msg_namelen = static_cast<socklen_t>(addr.size());

    wire::encode_header(h, sstate.header_of(slot));

    sstate.iovecs[slot].header_iovec.iov_base = sstate.header_of(slot).data();
    sstate.iovecs[slot].payload_iovec.iov_base = sstate.payload_area(slot).data();
    sstate.iovecs[slot].payload_iovec.iov_len = payload_len;
    sstate.tags[slot] = tag;
    sstate.msg_count++;

    return sstate.payload_area(slot).data();
}

// The header of datagram `i` as it will be sent: in the datagram slot, or in front of the payload in a message slot.
std::span<std::byte, wire::header_size> sstate_header(sender_state& sstate, size_t i)
{
    return std::span<std::byte, wire::header_size>(static_cast<std::byte*>(sstate.iovecs[i].header_iovec.iov_base),
                                                   wire::header_size);
}

// A message of one datagram, sent from its message slot: the header is written in front of the payload. False when the
// round is full.
bool sstate_prepare_slot_msg(sender_state& sstate, mdp_peer& peer, std::byte* payload, uint32_t size, uint64_t msg_id)
{
    if (sstate.msg_count >= sstate.datagram_slots) {
        return false;
    }
    const size_t at = sstate.msg_count;
    struct mmsghdr& msg = sstate.messages[at];
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): sendmmsg() takes a mutable name it only reads
    msg.msg_hdr.msg_name = const_cast<void*>(static_cast<const void*>(peer.addr.data()));
    msg.msg_hdr.msg_namelen = static_cast<socklen_t>(peer.addr.size());
    static_assert(message_slots::head_room >= wire::header_size);
    sstate.iovecs[at].header_iovec.iov_base = payload - wire::header_size;
    sstate.iovecs[at].payload_iovec.iov_base = payload;
    sstate.iovecs[at].payload_iovec.iov_len = size;
    wire::encode_header({ .id = msg_id, .size = size }, sstate_header(sstate, at));
    sstate.tags[at] = tx_tag{ .cls = wire::pkt_class::data, .peer = &peer, .retransmitted_entries = 0 };
    sstate.msg_count++;
    return true;
}

// One block of a message of `total` bytes; `len` is the block's payload (the block size,
// or the rest of the message for the last block).
std::byte* sstate_prepare_block_msg(sender_state& sstate,
                                    mdp_peer& peer,
                                    uint32_t total,
                                    uint32_t len,
                                    uint64_t msg_id,
                                    uint32_t block)
{
    tx_tag tag{ .cls = wire::pkt_class::data, .peer = &peer, .retransmitted_entries = 0 };
    tag.block = true;
    return sstate_prepare_msg(
        sstate, peer.addr, { .flags = wire::flag_multipart, .id = msg_id, .size = total, .block = block }, len, tag);
}

// `answers` is the incarnation of the receiver's run that the confirmation answers (header id field).
std::byte* sstate_prepare_service_msg(sender_state& sstate,
                                      const endpoint& addr,
                                      uint8_t type,
                                      uint32_t size,
                                      // cppcheck-suppress passedByValue ; the tag is a small trivially copyable struct
                                      tx_tag tag,
                                      uint64_t answers)
{
    const auto flags = static_cast<uint8_t>(wire::flag_service | type);
    return sstate_prepare_msg(sstate, addr, { .flags = flags, .id = answers, .size = size }, size, tag);
}

// What a confirmation of one peer carries besides its entries.
struct confirmation_head
{
    uint64_t watermark;
    uint64_t incarnation; // ours, toward this peer
    uint64_t answers;     // the peer's run we know (0: none)
};

// Stores the checksum of every prepared datagram.
void sstate_seal(context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    const bool enabled = inst.cfg.checksum == checksum_mode::crc32c;
    for (size_t i = 0; i < sstate.msg_count; i++) {
        wire::seal(sstate_header(sstate, i),
                   std::span<const std::byte>(static_cast<const std::byte*>(sstate.iovecs[i].payload_iovec.iov_base),
                                              sstate.iovecs[i].payload_iovec.iov_len),
                   enabled);
    }
}

// Entries of one peer into confirmation datagrams (each carries the watermark);
// an entry is never split. The caller made sure there are enough free slots. One-word entries
// go before blocks entries: the reader cannot size a blocks entry of a message it does not know
// and stops there.
void sstate_prepare_confirmations(sender_state& sstate, mdp_peer& peer, const confirmation_head& head)
{
    std::vector<receiver_window::entry_out>& entries = sstate.entries;
    std::vector<uint64_t>& words = sstate.words;
    // One-word entries first, in their order, then the reports. poll() gives them so; a stable partition allocates, and is
    // not asked for what is in order.
    const auto one_word = [](const receiver_window::entry_out& e) { return e.bits.empty(); };
    if (!std::ranges::is_partitioned(entries, one_word)) {
        std::ranges::stable_partition(entries, one_word);
    }
    size_t next = 0;
    while (next < entries.size()) {
        words.clear();
        uint32_t repeats = 0;
        while (next < entries.size() && words.size() + entries[next].words() <= sstate.msg_confirms_capacity) {
            const auto& e = entries[next++];
            if (!e.bits.empty()) {
                wire::append_blocks_entry(words, wire::entry_id(e.word), e.bits);
            } else {
                words.push_back(e.word);
            }
            repeats += e.repeat ? 1 : 0;
        }
        if (words.empty()) {
            return; // an entry larger than a datagram cannot be sent (poll() does not produce one)
        }
        const auto size = static_cast<uint32_t>((words.size() + wire::confirmation_prefix_words) * sizeof(uint64_t));
        std::byte* out = sstate_prepare_service_msg(
            sstate,
            peer.addr,
            wire::service_confirmation,
            size,
            tx_tag{ .cls = wire::pkt_class::confirmation, .peer = &peer, .retransmitted_entries = repeats },
            head.answers);
        if (out == nullptr) {
            return;
        }
        wire::encode_confirmation(std::span<std::byte>(out, size), head.watermark, head.incarnation, words);
    }
}

void sstate_prepare_heartbeat(context::impl& inst, mdp_peer& peer, const confirmation_head& head)
{
    std::byte* out =
        sstate_prepare_service_msg(inst.sstate,
                                   peer.addr,
                                   wire::service_confirmation,
                                   wire::confirmation_prefix_bytes,
                                   tx_tag{ .cls = wire::pkt_class::heartbeat, .peer = &peer, .retransmitted_entries = 0 },
                                   head.answers);
    if (out != nullptr) {
        wire::encode_confirmation(
            std::span<std::byte>(out, wire::confirmation_prefix_bytes), head.watermark, head.incarnation, {});
    }
}

// The closing notice to a peer while this instance is closing: at once, then at every heartbeat delay (also
// empty: it tells the peer we are stopping), and when refused ids are due (the ids of new messages that
// arrived while closing, repeated with back-off until the peer's watermark passes them).
void sstate_prepare_closing(context::impl& inst, mdp_peer& peer, const confirmation_head& head, time_point now)
{
    sender_state& sstate = inst.sstate;
    const size_t capacity = (sstate.payload_max_size / sizeof(uint64_t)) - 1;
    for (size_t i = 0; i < inst.cfg.max_closing_datagrams_per_peer && sstate.msg_count < sstate.datagram_slots; i++) {
        std::vector<uint64_t>& ids = sstate.refused_ids;
        peer.rwin.poll_refused(now, capacity, ids);
        if (ids.empty() && (i > 0 || peer.last_notice_sent + inst.cfg.peer_heartbeat_delay > now)) {
            return;
        }
        const auto size = static_cast<uint32_t>((ids.size() + 1) * sizeof(uint64_t));
        std::byte* out =
            sstate_prepare_service_msg(sstate,
                                       peer.addr,
                                       wire::service_closing,
                                       size,
                                       tx_tag{ .cls = wire::pkt_class::closing, .peer = &peer, .retransmitted_entries = 0 },
                                       head.answers);
        if (out == nullptr) {
            return;
        }
        wire::encode_closing(std::span<std::byte>(out, size), head.incarnation, ids);
        peer.last_notice_sent = now;
        if (ids.size() < capacity) {
            return;
        }
    }
}

// The confirmations that are due for the peer, or a heartbeat when the last
// service packet is older than the heartbeat delay.
void sender_prepare_service_messages(context::impl& inst, mdp_peer& peer, time_point now)
{
    sender_state& sstate = inst.sstate;
    // Taken before the incarnations are read: news that arrives meanwhile sets it again.
    const bool hello = peer.hello_due.exchange(false, std::memory_order_relaxed);
    const confirmation_head head{ .watermark = peer.swin.watermark(), .incarnation = peer.my_inc, .answers = peer.peer_inc };
    const bool peer_closing = peer.closing;
    // A peer that is closing waits for our watermark to pass what it confirmed or refused: tell it at every advance. Any
    // peer is told after config::watermark_announce_ids of them, so that what it keeps of confirmed ids stays small.
    const uint64_t every = announce_period(inst);
    const bool watermark_news = head.watermark > peer.announced_watermark &&
                                (peer_closing || (every != 0 && head.watermark - peer.announced_watermark >= every));
    inst.note_anomalies(peer);

    // Incomplete messages that got no new block for too long are released.
    const size_t expired = peer.rwin.expire(now);
    if (expired != 0U) {
        add(peer.ctrs.reassemblies_expired, expired);
        add(inst.ctrs.reassemblies_expired, expired);
        SPDLOG_LOGGER_DEBUG(inst.log,
                            "[receiver] {} incomplete message(s) from {} released: no new block for {}ms",
                            expired,
                            to_string(peer.addr),
                            inst.cfg.reassembly_timeout.count());
    }

    // A few datagrams of entries per peer per round.
    bool any = false;
    for (size_t i = 0; i < inst.cfg.max_confirmation_datagrams_per_peer && sstate.msg_count < sstate.datagram_slots; i++) {
        peer.rwin.poll(now, sstate.msg_confirms_capacity, !inst.holds_confirmations(), sstate.entries);
        if (sstate.entries.empty()) {
            break;
        }
        any = true;
        sstate_prepare_confirmations(sstate, peer, head);
    }
    if (any) {
        peer.last_heartbeat_sent = now;
        peer.announced_watermark = head.watermark;
    } else if (sstate.msg_count >= sstate.datagram_slots) {
        if (hello) {
            peer.hello_due.store(true, std::memory_order_relaxed);
        }
    } else if (hello || watermark_news || peer.last_heartbeat_sent + inst.cfg.peer_heartbeat_delay <= now) {
        // A heartbeat is also the hello: it announces our incarnation, and is repeated every
        // delay until the peer has answered (and after, as a heartbeat).
        sstate_prepare_heartbeat(inst, peer, head);
        peer.last_heartbeat_sent = now;
        peer.announced_watermark = head.watermark;
    }
    if (inst.closing.load(std::memory_order_acquire)) {
        sstate_prepare_closing(inst, peer, head, now);
    }
}

// The payload of the datagram prepared last is block `block` of its message, where it is: the slot's payload iovec points at
// it and the slot holds the message's list until the datagrams of the round have been given to the kernel, so that a
// confirmation that arrives between preparing and sending cannot give the block back. Nothing is copied.
void sstate_point_at_block(sender_state& sstate, std::shared_ptr<const buffer>& message, uint32_t block)
{
    const size_t slot = sstate.msg_count - 1;
    // A message with blocks is a block_list; sendmmsg() takes a mutable base it only reads.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast,cppcoreguidelines-pro-type-static-cast-downcast)
    sstate.iovecs[slot].payload_iovec.iov_base = const_cast<std::byte*>(static_cast<const block_list&>(*message).block(block));
    sstate.pinned[slot] = std::move(message);
}

// Whether the peer has a whole round's worth of data that the limit in flight lets go: then holding it back gathers
// nothing.
bool full_round_waits(const context::impl& inst, mdp_peer& peer, size_t allowance)
{
    const size_t limit = inst.cfg.max_datagrams_in_flight;
    if (limit != 0 && peer.swin.in_flight() + allowance > limit) {
        return false;
    }
    return peer.swin.blocks_waiting() || peer.send_queue.size() + peer.out_queue.size() >= allowance ||
           peer.backlog.size() >= allowance;
}

// Moves what has to be transmitted into the datagram batch: retransmissions that
// are due and messages queued by send(), a few per peer per round.
void sender_prepare_data_messages(context::impl& inst, mdp_peer& peer, time_point now)
{
    sender_state& sstate = inst.sstate;
    if (sstate.msg_count >= sstate.datagram_slots) {
        return;
    }
    const size_t room = sstate.datagram_slots - sstate.msg_count;
    std::vector<mdp_peer::tx_item>& items = sstate.items;
    std::vector<sender_window::event>& events = sstate.events;
    items.clear();
    events.clear();
    const size_t allowance = std::min(room, inst.cfg.max_data_datagrams_per_peer);
    if (now < sstate.data_after && !full_round_waits(inst, peer, allowance)) {
        return;
    }
    // The share of the round that blocks keep while a queued message waits: a percentage of the allowance, one datagram at
    // least.
    const size_t block_reserve = std::max<size_t>(1, ((allowance * inst.cfg.block_share_percent) + percent - 1) / percent);
    // Ids above the sender's watermark stay within what the receiver's window holds, the span of the plan, less the ids by
    // which its watermark may be behind (it is announced every watermark_announce_ids ids, and a round more may pass
    // before the announcement is sent): an id the window cannot hold is dropped unconfirmed and waits for a retransmission.
    const size_t span = inst.plan.span;
    const size_t behind = span < announcements_in_span ? 0 : announcements_behind * announce_period(inst);
    const size_t max_span = std::min<size_t>(inst.cfg.max_enqueued_packets, span - behind);
    peer.collect_tx(now,
                    {
                        .room = allowance,
                        .block_reserve = block_reserve,
                        .block_share_percent = inst.cfg.block_share_percent,
                        .max_span = max_span,
                        .max_in_flight = inst.cfg.max_datagrams_in_flight,
                    },
                    items,
                    events);
    // What ends from here to the sends keeps its slot, which the datagrams of the round point into: a callback may reset
    // the peer, and the path may refuse a datagram. What ended inside collect_tx() has no datagram and its slot is free.
    if (!items.empty()) {
        peer.slots.hold();
        sstate.holding.push_back(&peer);
    }
    inst.publish_events(peer, events, now);
    inst.note_anomalies(peer);
    const uint64_t p = sstate.payload_max_size;
    // A message of one datagram is in its slot; everything else is a block of a larger message.
    for (auto& m : items) {
        const uint64_t n = m.size;
        const bool of_blocks = m.slot == nullptr;
        if (!of_blocks) {
            if (!sstate_prepare_slot_msg(sstate, peer, m.slot, m.size, m.id)) {
                continue;
            }
        } else {
            const uint64_t len = blocks::block_length(n, p, m.block);
            if (sstate_prepare_block_msg(sstate, peer, static_cast<uint32_t>(n), static_cast<uint32_t>(len), m.id, m.block) ==
                nullptr) {
                continue;
            }
        }
        tx_tag& tag = sstate.tags[sstate.msg_count - 1];
        tag.retransmission = m.retransmission;
        tag.early = m.early;
        // The blocks of a long message are a burst that nothing bounds: they are not made cheaper to send.
        tag.segmentable = n <= inst.cfg.send_segmentation_max_message;
        if (of_blocks) {
            sstate_point_at_block(sstate, m.whole, m.block);
        }
    }
    items.clear(); // lets go of the lists of larger messages that no datagram slot holds
}

// Copies datagram `i` of the prepared slots (header and payload) into `out`.
std::span<const std::byte> slot_datagram(sender_state& sstate, size_t i, std::span<std::byte> out)
{
    const auto h = sstate_header(sstate, i);
    const size_t payload = sstate.iovecs[i].payload_iovec.iov_len;
    std::ranges::copy(h, out.begin());
    std::memcpy(out.data() + h.size(), sstate.iovecs[i].payload_iovec.iov_base, payload);
    return out.first(h.size() + payload);
}

void hold(context::impl& inst,
          mdp_peer& peer,
          const tx_tag& tag,
          std::span<const std::byte> datagram,
          std::chrono::steady_clock::time_point due)
{
    inst.sstate.held.emplace(
        due, sender_state::held_datagram{ .peer = peer.shared_from_this(), .tag = tag, .datagram = buffer(datagram) });
    add(inst.ctrs.filter_delayed);
}

// A datagram the sender decided to send: counted whatever the packet filter does to it.
void count_decided(atomic_counters& c, const tx_tag& tag, uint64_t bytes)
{
    add(c.tx_decided_packets);
    add(c.tx_decided_bytes, bytes);
    if (tag.retransmission) {
        add(c.tx_decided_retransmission_packets);
        add(c.tx_decided_retransmission_bytes, bytes);
    }
    if (tag.early) {
        add(c.tx_decided_early_retransmission_packets);
    }
}

// Builds `batch`: the prepared datagrams that the packet filter lets through at
// once, then the held ones that are due (the filter judged them already).
void sender_build_batch(context::impl& inst, std::chrono::steady_clock::time_point now)
{
    sender_state& sstate = inst.sstate;
    sstate.batch.clear();
    sstate.batch_tags.clear();
    sstate.released.clear();
    const size_t prepared = sstate.msg_count;
    const bool per_peer = inst.cfg.peer_traffic_counters;
    for (size_t i = 0; i < prepared; i++) {
        // The decision to send, counted before the filter judges the datagram.
        count_decided(inst.ctrs, sstate.tags[i], wire::header_size + sstate.iovecs[i].payload_iovec.iov_len);
        if (per_peer) {
            count_decided(
                sstate.tags[i].peer->ctrs, sstate.tags[i], wire::header_size + sstate.iovecs[i].payload_iovec.iov_len);
        }
        if (inst.cfg.filter) {
            const auto datagram = slot_datagram(sstate, i, sstate.scratch.span());
            const tx_tag& tag = sstate.tags[i];
            const auto v = inst.cfg.filter(filter_direction::tx, tag.peer->addr, datagram);
            if (v.drop) {
                add(inst.ctrs.filter_tx_dropped);
                add(tag.peer->ctrs.filter_tx_dropped);
                continue;
            }
            if (v.corrupt_bit >= 0 && static_cast<uint64_t>(v.corrupt_bit) < datagram.size() * wire::bits_per_byte) {
                // The datagram stays in the slot untouched (the message is kept for retransmission): a changed copy goes out.
                const buffer changed = wire::flip_bit(datagram, v.corrupt_bit);
                add(inst.ctrs.filter_corrupted);
                if (v.duplicate) {
                    add(inst.ctrs.filter_duplicated);
                    tx_tag copy = tag;
                    copy.retransmission = false;
                    copy.early = false;
                    copy.retransmitted_entries = 0;
                    hold(inst, *tag.peer, copy, changed.cspan(), now + v.duplicate_delay);
                }
                hold(inst, *tag.peer, tag, changed.cspan(), now + v.delay);
                continue;
            }
            if (v.duplicate) {
                add(inst.ctrs.filter_duplicated);
                tx_tag copy = tag; // counted as a datagram sent, not as a retransmission
                copy.retransmission = false;
                copy.early = false;
                copy.retransmitted_entries = 0;
                hold(inst, *tag.peer, copy, datagram, now + v.duplicate_delay);
            }
            if (v.delay.count() > 0) {
                hold(inst, *tag.peer, tag, datagram, now + v.delay);
                continue;
            }
        }
        sstate.batch.push_back(sstate.messages[i]);
        sstate.batch_tags.push_back(sstate.tags[i]);
    }
    // Held datagrams that are due take the free slots.
    size_t used = prepared;
    while (!sstate.held.empty() && sstate.held.begin()->first <= now && used < sstate.datagram_slots) {
        sstate.released.push_back(std::move(sstate.held.begin()->second));
        sstate.held.erase(sstate.held.begin());
        const auto& h = sstate.released.back();
        const auto header = sstate.header_of(used);
        const size_t payload = h.datagram.size() - wire::header_size;
        std::ranges::copy(h.datagram.cspan().first(header.size()), header.begin());
        std::ranges::copy(h.datagram.cspan().subspan(header.size(), payload), sstate.payload_area(used).begin());
        sstate.iovecs[used].header_iovec.iov_base = header.data();
        sstate.iovecs[used].payload_iovec.iov_base = sstate.payload_area(used).data();
        sstate.iovecs[used].payload_iovec.iov_len = payload;
        struct mmsghdr m = {};
        m.msg_hdr.msg_iov = &sstate.iovecs[used].header_iovec;
        m.msg_hdr.msg_iovlen = 2;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): sendmmsg() takes a mutable name it only reads
        m.msg_hdr.msg_name = const_cast<void*>(static_cast<const void*>(h.peer->addr.data()));
        m.msg_hdr.msg_namelen = static_cast<socklen_t>(h.peer->addr.size());
        sstate.batch.push_back(m);
        sstate.batch_tags.push_back(h.tag);
        used++;
    }
}

// The kernel refused the datagram `tag` describes as larger than the path MTU to its peer. The
// datagram is counted and dropped; the first time for a peer, the peer is refused for data and
// its messages end with an error event (see mdp_peer::refuse_path).
void sender_refuse_datagram(context::impl& inst, const tx_tag& tag, std::chrono::steady_clock::time_point now)
{
    mdp_peer& peer = *tag.peer;
    add(inst.ctrs.datagrams_refused_mtu);
    add(peer.ctrs.datagrams_refused_mtu);
    std::vector<sender_window::event> events;
    if (peer.refuse_path(events)) {
        // What the kernel knows of the path now (an ICMP "fragmentation needed" lowered it).
        const auto mtu = inst.lookup_mtu(peer.addr);
        if (mtu) {
            peer.path_mtu.store(*mtu, std::memory_order_relaxed);
        }
        inst.note_peer_refused(peer, mtu.value_or(0), "the kernel refused a datagram");
    }
    inst.publish_events(peer, events, now);
}

// Counts one datagram that the kernel took, in the counters of the instance or of its peer.
void count_taken(atomic_counters& c, const tx_tag& tag, uint64_t bytes)
{
    count_tx(c, tag.cls, bytes);
    if (tag.retransmission) {
        add(c.retransmissions_data);
    }
    if (tag.block) {
        add(c.blocks_sent);
        add(c.blocks_retransmitted, tag.retransmission ? 1 : 0);
    }
    if (tag.retransmitted_entries != 0U) {
        add(c.retransmissions_confirmation, tag.retransmitted_entries);
    }
}

// Counts the datagrams `first` to `first + n` of the batch, which the kernel took: by class, for the instance and for
// their peers.
void count_sent(context::impl& inst, size_t first, size_t n)
{
    sender_state& sstate = inst.sstate;
    const bool per_peer = inst.cfg.peer_traffic_counters;
    for (size_t i = first; i < first + n; i++) {
        const struct mmsghdr* msg = &sstate.batch[i];
        const tx_tag& tag = sstate.batch_tags[i];
        count_taken(inst.ctrs, tag, msg->msg_len);
        if (per_peer) {
            count_taken(tag.peer->ctrs, tag, msg->msg_len);
        }
    }
}

// The size of datagram `m` of the batch: its two iovecs.
size_t datagram_length(const struct mmsghdr& m)
{
    return m.msg_hdr.msg_iov[0].iov_len + m.msg_hdr.msg_iov[1].iov_len;
}

// Makes of the batch the messages that go to the kernel with UDP_SEGMENT: a run of segmentable datagrams to one address, equal
// in size but for the last, is one message of several datagrams.
void sstate_group(sender_state& sstate)
{
    sstate.gso_messages.clear();
    sstate.gso_datagrams.clear();
    sstate.gso_iovecs.clear();
    const size_t n = sstate.batch.size();
    size_t i = 0;
    while (i < n) {
        const struct mmsghdr& first = sstate.batch[i];
        const size_t size = datagram_length(first);
        const size_t limit =
            sstate.batch_tags[i].segmentable ? std::min(sender_state::gso_max_segments, sender_state::gso_max_bytes / size) : 1;
        size_t k = 1;
        size_t total = size;
        bool short_last = false;
        while (i + k < n && k < limit && !short_last) {
            const struct mmsghdr& next = sstate.batch[i + k];
            const size_t next_size = datagram_length(next);
            if (!sstate.batch_tags[i + k].segmentable || next.msg_hdr.msg_name != first.msg_hdr.msg_name || next_size > size ||
                total + next_size > sender_state::gso_max_bytes) {
                break;
            }
            total += next_size;
            short_last = next_size < size;
            k++;
        }
        struct mmsghdr m = {};
        m.msg_hdr.msg_name = first.msg_hdr.msg_name;
        m.msg_hdr.msg_namelen = first.msg_hdr.msg_namelen;
        const size_t at = sstate.gso_iovecs.size();
        for (size_t j = 0; j < k; j++) {
            sstate.gso_iovecs.push_back(sstate.batch[i + j].msg_hdr.msg_iov[0]);
            sstate.gso_iovecs.push_back(sstate.batch[i + j].msg_hdr.msg_iov[1]);
        }
        m.msg_hdr.msg_iov = sstate.gso_iovecs.data() + at;
        m.msg_hdr.msg_iovlen = 2 * k;
        if (k > 1) {
            auto& control = sstate.gso_controls[sstate.gso_messages.size()];
            m.msg_hdr.msg_control = control.raw.data();
            m.msg_hdr.msg_controllen = control.raw.size();
            auto* c =
                reinterpret_cast<struct cmsghdr*>(control.raw.data()); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            c->cmsg_level = IPPROTO_UDP;
            c->cmsg_type = UDP_SEGMENT;
            c->cmsg_len = CMSG_LEN(sizeof(uint16_t));
            const auto segment = static_cast<uint16_t>(size);
            std::memcpy(CMSG_DATA(c), &segment, sizeof(segment));
        }
        sstate.gso_messages.push_back(m);
        sstate.gso_datagrams.push_back(k);
        i += k;
    }
}

// Sends the batch from datagram `msg_sent` on, one datagram to a message. Returns false when the instance failed or is
// stopping.
bool send_one_by_one(context::impl& inst, std::chrono::steady_clock::time_point now, size_t msg_sent)
{
    // cppcheck-suppress constVariableReference ; sendmmsg() takes the batch non-const
    sender_state& sstate = inst.sstate;
    const size_t count = sstate.batch.size();
    while (msg_sent < count) {
        if (inst.stopping()) {
            return false;
        }
        const int r =
            sendmmsg(inst.sock.native_handle(), sstate.batch.data() + msg_sent, static_cast<unsigned int>(count - msg_sent), 0);
        if (r <= 0) {
            int err = errno;
            SPDLOG_LOGGER_DEBUG(
                inst.log, "[sender] sendmmsg(): r={}, errno={} ({})", r, err, std::generic_category().message(err));

            if (err == EAGAIN || err == EWOULDBLOCK || err == EINTR || err == ECONNREFUSED) {
                continue;
            }
            if (err == EMSGSIZE) {
                // The datagram at the head of the batch is larger than the path MTU (the path
                // changed after the check at connect(), or the check could not tell): it is not
                // sent and nothing is fragmented. This peer ends, the others go on.
                sender_refuse_datagram(inst, sstate.batch_tags[msg_sent], now);
                msg_sent++;
                continue;
            }
            // stop() shuts the socket down to wake the receiver: a send that races it fails with EPIPE; that is not a failure.
            if (inst.stopping()) {
                return false;
            }

            SPDLOG_LOGGER_ERROR(inst.log, "[sender] sendmmsg() failed, stopping the instance");
            inst.fail({
                .code = error_code::send_failed,
                .sys_errno = err,
                .message = "sendmmsg() failed: " + std::generic_category().message(err),
            });
            return false;
        }
        const auto sent = static_cast<size_t>(r);
        add(inst.io_ctrs.sendmmsg_calls);
        add(inst.io_ctrs.sendmmsg_datagrams, sent);
        SPDLOG_LOGGER_TRACE(inst.log, "[sender] sendmmsg() sent {} of {}", r, count - msg_sent);

        count_sent(inst, msg_sent, sent);

        msg_sent += sent;
    }
    return true;
}

// The errors with which a kernel or a device says that it does not take segmentation (the others are not about it).
bool refuses_segmentation(int err)
{
    return err == EINVAL || err == EIO || err == EOPNOTSUPP || err == ENOPROTOOPT;
}

// Sends the batch with segmentation; returns the datagrams it took. The rest is for send_one_by_one: the kernel refused a
// message (a size, an error that is not about segmentation and is handled there, or segmentation itself, which is then off from
// now on).
size_t send_segmented(context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    sstate_group(sstate);
    const size_t groups = sstate.gso_messages.size();
    size_t group = 0;
    size_t datagrams = 0;
    while (group < groups) {
        if (inst.stopping()) {
            return datagrams;
        }
        const int r = sendmmsg(
            inst.sock.native_handle(), sstate.gso_messages.data() + group, static_cast<unsigned int>(groups - group), 0);
        if (r <= 0) {
            const int err = errno;
            if (err == EAGAIN || err == EWOULDBLOCK || err == EINTR || err == ECONNREFUSED) {
                continue;
            }
            // stop() shuts the socket down: a send that races it fails, which says nothing about segmentation.
            if (refuses_segmentation(err) && !inst.stopping()) {
                SPDLOG_LOGGER_WARN(
                    inst.log,
                    "[sender] sendmmsg() with UDP_SEGMENT failed ({}): datagrams are sent one by one from now on",
                    std::generic_category().message(err));
                sstate.segmentation = false;
            }
            return datagrams;
        }
        const auto sent = static_cast<size_t>(r);
        const size_t first = datagrams;
        for (size_t g = group; g < group + sent; g++) {
            for (size_t j = 0; j < sstate.gso_datagrams[g]; j++) {
                sstate.batch[datagrams + j].msg_len = static_cast<unsigned int>(datagram_length(sstate.batch[datagrams + j]));
            }
            datagrams += sstate.gso_datagrams[g];
        }
        add(inst.io_ctrs.sendmmsg_calls);
        add(inst.io_ctrs.sendmmsg_datagrams, datagrams - first);
        count_sent(inst, first, datagrams - first);
        group += sent;
    }
    return datagrams;
}

// A round that began at `now` found nothing to send: whether to hold the next data back for a while, so that messages
// gather (config::send_wait).
void sender_gather(context::impl& inst, std::chrono::steady_clock::time_point now)
{
    sender_state& sstate = inst.sstate;
    const config& cfg = inst.cfg;
    const size_t sent = std::exchange(sstate.sent_since_wait, 0);
    const auto cycle = now - sstate.wait_entered;
    sstate.wait_entered = now;
    if (sent != 0 && sender_gathers(cfg, sent, cycle, sstate.last_wait)) {
        sstate.data_after = now + cfg.send_wait_pause;
    }
}

bool sender_send_messages(context::impl& inst, std::chrono::steady_clock::time_point now)
{
    // cppcheck-suppress constVariableReference ; sendmmsg() takes the batch non-const
    sender_state& sstate = inst.sstate;
    sstate_seal(inst);
    sender_build_batch(inst, now);
    if (sstate.batch.empty()) {
        sender_gather(inst, now);
        return false;
    }

    const size_t count = sstate.batch.size();
    const size_t msg_sent = sstate.segmentation ? send_segmented(inst) : 0;
    if (msg_sent < count && !send_one_by_one(inst, now, msg_sent)) {
        return false;
    }
    sstate.sent_since_wait += count;
    return true;
}

// The kernel has copied what it was given: the datagram slots let go of the messages they pointed into, and what ended during
// the round gets its message slot back.
void sstate_unpin(sender_state& sstate)
{
    for (mdp_peer* const peer : sstate.holding) {
        peer->slots.let_go();
    }
    sstate.holding.clear();
    for (size_t i = 0; i < sstate.msg_count; i++) {
        sstate.pinned[i].reset();
    }
}

// The closing notices of the round have been given to the kernel, or dropped by the packet filter as a network would: their
// peers have been told.
void sstate_mark_told(const sender_state& sstate)
{
    for (size_t i = 0; i < sstate.msg_count; i++) {
        if (sstate.tags[i].cls == wire::pkt_class::closing) {
            sstate.tags[i].peer->notice_gone = true;
        }
    }
}

// The list of the records, taken again when the table has changed.
void sstate_list_peers(context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    if (const uint64_t generation = inst.peers.generation(); generation != sstate.peers_generation) {
        sstate.peers_generation = generation;
        inst.peers.get_all_peers(sstate.peers); // into the vector made for max_peers records
    }
}

// Removes peers that are idle: unpinned, silent for peer_heartbeat_timeout, with
// no state of any kind (see mdp_peer::evict_if_idle).
void sender_evict_idle_peers(context::impl& inst, std::chrono::steady_clock::time_point now)
{
    sender_state& sstate = inst.sstate;
    if (now < sstate.next_eviction_check) {
        return;
    }
    sstate.next_eviction_check = now + sender_state::eviction_period;
    for (const auto& peer : sstate.peers) {
        if (!peer->evict_if_idle(now, inst.cfg.peer_heartbeat_timeout)) {
            continue;
        }
        inst.peers.erase(peer);
        add(inst.ctrs.peers_evicted);
        SPDLOG_LOGGER_INFO(
            inst.log, "[peers] peer {} idle for {}ms: evicted", to_string(peer->addr), inst.cfg.peer_heartbeat_timeout.count());
        if (inst.cfg.on_peer_evicted) {
            inst.engine.outside([&] { inst.cfg.on_peer_evicted(peer->id, peer->addr); });
        }
    }
}

} // namespace

bool send_round(context::impl& inst, std::chrono::steady_clock::time_point now)
{
    sender_state& sstate = inst.sstate;
    sstate.msg_count = 0;
    sstate_list_peers(inst);
    sender_evict_idle_peers(inst, now);
    sstate_list_peers(inst);
    for (const auto& peer : sstate.peers) {
        // cppcheck-suppress useStlAlgorithm ; the loop reads as the check it is
        if (peer->id_exhausted.load(std::memory_order_relaxed)) {
            inst.fail({
                .code = error_code::id_space_exhausted,
                .sys_errno = 0,
                .message = "message ids to " + to_string(peer->addr) + " passed 2^53",
            });
            return false;
        }
    }

    // First - confirmations
    for (const auto& peer : sstate.peers) {
        if (!peer->blacklisted.load(std::memory_order_relaxed)) {
            sender_prepare_service_messages(inst, *peer, now);
        }
    }

    // Next - the messages queued by send() and retransmissions
    for (const auto& peer : sstate.peers) {
        if (!peer->blacklisted.load(std::memory_order_relaxed) && !peer->mtu_refused.load(std::memory_order_relaxed)) {
            sender_prepare_data_messages(inst, *peer, now);
        }
    }

    const bool sent = sender_send_messages(inst, now);
    if (inst.closing.load(std::memory_order_acquire) && !inst.stopping()) {
        sstate_mark_told(sstate);
    }
    sstate_unpin(sstate);
    return sent;
}

} // namespace mdp
