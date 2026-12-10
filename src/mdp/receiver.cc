#include "receiver.h"

#include "engine.h"
#include "instance.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "mutation.h" // NOLINT(misc-include-cleaner): used inside #ifdef MDP_MUTATIONS
#include "peer.h"
#include "sender.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "timing.h"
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
#include <mutex>
#include <netinet/in.h>
#include <optional>
#include <span>
#include <string>
#include <sys/socket.h>
#include <system_error>
#include <utility>
#include <vector>

namespace mdp {

namespace {

// A warning that repeats is logged at the 1st, 16th, 256th ... occurrence.
constexpr uint64_t warning_repeat_factor = 16;

// The record of `addr`, or null: from the one the last datagram was for while the table is the same. What is returned
// refers to receiver_state::last_peer, which holds until the next lookup: no count is changed for a datagram.
const std::shared_ptr<mdp_peer>& record_of(context::impl& inst, const endpoint& addr)
{
    receiver_state& rstate = inst.rstate;
    const uint64_t generation = inst.peers.generation();
    if (rstate.last_peer && generation == rstate.last_generation && addr == rstate.last_address) {
        return rstate.last_peer;
    }
    rstate.last_peer = inst.peers.get_peer_by_addr(addr);
    rstate.last_address = addr;
    rstate.last_generation = generation;
    return rstate.last_peer;
}

// Counts a datagram for the peer it came from, creating the peer for well-formed
// datagrams only: a malformed datagram is attributed to a peer that exists.
const std::shared_ptr<mdp_peer>& peer_for(context::impl& inst, const endpoint& addr, const wire::parsed& p, size_t len)
{
    const std::shared_ptr<mdp_peer>& peer = record_of(inst, addr); // null: the same reference serves to say so
    if (p.cls == wire::pkt_class::malformed) {
        if (peer) {
            count_rx(peer->ctrs, p.cls, p.why, len);
        }
        return peer;
    }
    // A closing instance takes no new peers and has nothing to say to a stranger; a closing notice
    // from an address that is not a peer is of no use to anybody.
    if (!peer && p.cls == wire::pkt_class::closing) {
        return peer;
    }
    if (!peer && inst.closing.load(std::memory_order_acquire)) {
        add(inst.ctrs.peers_refused_closing);
        if (!inst.closing_peer_logged.exchange(true, std::memory_order_relaxed)) {
            SPDLOG_LOGGER_INFO(inst.log,
                               "[peers] closing: datagrams from {} (no peer record) are dropped, no record is made",
                               to_string(addr));
        }
        return peer;
    }
    // The path of a new peer is tested before send() can find the record: a message accepted for a record that is refused
    // afterwards would never be sent and never end.
    if (!peer) {
        std::optional<size_t> refused_mtu;
        // The datagram is dropped, nothing is allocated for it: the sender repeats what is not confirmed.
        const auto refuse_limit = [&] {
            add(inst.ctrs.peers_refused_limit);
            if (!inst.peer_limit_logged.exchange(true, std::memory_order_relaxed)) {
                SPDLOG_LOGGER_WARN(
                    inst.log,
                    "[peers] {} has no peer record and no memory is free for one (max_peers {}): its datagrams are "
                    "dropped and counted (peers_refused_limit)",
                    to_string(addr),
                    inst.cfg.max_peers);
            }
        };
        if (inst.peers.full()) {
            refuse_limit();
            return peer;
        }
        peer_table::lookup found;
        try {
            found = inst.peers.get_or_create_peer(addr, [&](mdp_peer& made) { refused_mtu = inst.check_new_peer(made); });
        } catch (const peer_limit_error&) {
            refuse_limit();
            return peer;
        }
        inst.rstate.last_peer = found.peer;
        inst.rstate.last_generation = inst.peers.generation();
        if (found.created) {
            SPDLOG_LOGGER_INFO(inst.log, "[peers] new peer {}", to_string(addr));
            if (refused_mtu) {
                inst.log_peer_refused(*peer, *refused_mtu, "first contact");
            }
        }
    }
    peer->last_rx_ns.store(to_ns(inst.rstate.now()), std::memory_order_relaxed);
    if (inst.cfg.peer_traffic_counters) {
        count_rx(peer->ctrs, p.cls, p.why, len);
    }
    return peer;
}

// What follows a message that was queued for the application. Returns the failure of the
// instance that this message brings, if any: the caller reports it with fail() when it has done with the peer.
std::optional<error> message_accepted(context::impl& inst, mdp_peer& peer, uint64_t id)
{
    if (id < peer.max_id_seen) {
        add(peer.ctrs.reordered_seen);
        add(inst.ctrs.reordered_seen);
        if (peer.recovery) {
            peer.recovery->reorder_distance(peer.max_id_seen - id);
            inst.recovery->reorder_distance(peer.max_id_seen - id);
        }
    } else {
        peer.max_id_seen = id;
    }
    // More pending confirmations than allowed: the peer does not acknowledge.
    if (peer.rwin.confirmed() > inst.cfg.max_pending_confirmations) {
        return error{
            .code = error_code::confirmations_overflow,
            .sys_errno = 0,
            .message = "confirmations are not trimming: over " + std::to_string(inst.cfg.max_pending_confirmations) +
                       " pending for a peer",
        };
    }
    return std::nullopt;
}

// A message or block at or below the peer's watermark was dropped. Warns at the 1st, 16th, 256th ... drop: a restarted peer is
// recognised by its incarnation, so what remains is a late retransmission of a
// message the sender gave up, or a restarted peer whose clock stepped back and
// whose new run therefore looks older (its confirmations are dropped, see
// stale_incarnation).
void note_stale(const context::impl& inst, mdp_peer& peer)
{
    if (++peer.stale_seen < peer.stale_warn_at) {
        return;
    }
    peer.stale_warn_at *= warning_repeat_factor;
    SPDLOG_LOGGER_WARN(inst.log,
                       "[receiver] dropped {} stale datagrams from {} (ids at or below its watermark {}): late "
                       "retransmissions of messages it gave up, or a restarted peer whose clock stepped back "
                       "(its new run looks older than the old one)",
                       peer.stale_seen,
                       to_string(peer.addr),
                       peer.rwin.pccmid());
}

// A new message while this instance is closing: not stored, not confirmed; its id
// is kept to be named in the closing notice.
void refuse_new(context::impl& inst, mdp_peer& peer, uint64_t id, std::chrono::steady_clock::time_point now)
{
    add(peer.ctrs.messages_refused_closing);
    add(inst.ctrs.messages_refused_closing);
    if (!peer.rwin.refuse(id, now, inst.cfg.max_pending_confirmations)) {
        SPDLOG_LOGGER_DEBUG(
            inst.log, "[receiver] closing: refusal of message {} from {} not kept (too many)", id, to_string(peer.addr));
    }
}

// A message id above what the peer's window holds (statistics memory.span above its watermark): dropped unconfirmed. A peer
// that keeps to the window never does this; one that does not announce its watermark, or has a window of its own larger
// than ours, is told of in the log, once for the 1st, 16th, 256th ... such datagram.
void note_beyond(const context::impl& inst, mdp_peer& peer, uint64_t id)
{
    if (++peer.beyond_seen < peer.beyond_warn_at) {
        return;
    }
    peer.beyond_warn_at *= warning_repeat_factor;
    SPDLOG_LOGGER_WARN(
        inst.log,
        "[receiver] {} datagram(s) of {} dropped unconfirmed: id {} is more than {} above its watermark {} (the window "
        "of {} ids, memory_limit and max_peers make it); the sender repeats them once its watermark has come on",
        peer.beyond_seen,
        to_string(peer.addr),
        id,
        inst.plan.span,
        peer.rwin.pccmid(),
        inst.plan.span);
}

// A block of a message larger than one datagram.
void handle_block_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    const auto now = inst.rstate.now();
    if (inst.cfg.peer_traffic_counters) {
        add(peer->ctrs.blocks_received);
    }
    add(inst.ctrs.blocks_received);
    std::optional<error> failure;
    using bv = receiver_window::block_verdict;
    const msg_id id = p.h.id;
    const auto v = peer->rwin.add_block(
        { .id = id, .total = p.h.size, .block = p.h.block, .data = p.payload },
        now,
        [&](receiver_window::block_table& complete) { return inst.deliver(peer, id, complete); },
        !inst.closing.load(std::memory_order_acquire));
    const auto count = [&](std::atomic<uint64_t> atomic_counters::* c) {
        add(peer->ctrs.*c);
        add(inst.ctrs.*c);
    };
    switch (v) {
        case bv::accepted:
            break;
        case bv::completed:
            failure = message_accepted(inst, *peer, id);
            break;
        case bv::duplicate_block:
            count(&atomic_counters::blocks_duplicate);
            break;
        case bv::duplicate_message:
            count(&atomic_counters::blocks_duplicate);
            count(&atomic_counters::duplicates_dropped);
            break;
        case bv::stale:
            count(&atomic_counters::stale_dropped);
            note_stale(inst, *peer);
            break;
        case bv::oversized:
            count(&atomic_counters::blocks_oversized);
            SPDLOG_LOGGER_DEBUG(
                inst.log, "[receiver] block of message {} from {}: size {} refused", id, to_string(peer->addr), p.h.size);
            break;
        case bv::mismatch:
            count(&atomic_counters::blocks_mismatch);
            break;
        case bv::limit:
            // Not confirmed: the sender retransmits when there is room.
            count(&atomic_counters::blocks_dropped_limit);
            break;
        case bv::queue_full:
            count(&atomic_counters::rx_queue_full);
            break;
        case bv::refused:
            refuse_new(inst, *peer, id, now);
            break;
        case bv::beyond:
            count(&atomic_counters::window_span_dropped);
            note_beyond(inst, *peer, id);
            break;
    }
    if (failure) {
        inst.fail(std::move(*failure));
    }
}

void handle_data_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    const auto now = inst.rstate.now();
    switch (peer->rwin.classify(p.h.id)) {
        case receiver_window::verdict::stale:
            add(peer->ctrs.stale_dropped);
            add(inst.ctrs.stale_dropped);
            note_stale(inst, *peer);
            return;
        case receiver_window::verdict::duplicate:
#ifdef MDP_MUTATIONS
            if (mutation::active("skip_dedup")) {
                inst.deliver(peer, p.h.id, p.payload);
            }
#endif
            // The sender sent it again: our confirmation probably got lost.
            peer->rwin.rearm(p.h.id, now);
            add(peer->ctrs.duplicates_dropped);
            add(inst.ctrs.duplicates_dropped);
            return;
        case receiver_window::verdict::beyond:
            // Past the window of ids this peer is held to: not confirmed, the sender repeats it when the watermark has come on.
            add(peer->ctrs.window_span_dropped);
            add(inst.ctrs.window_span_dropped);
            note_beyond(inst, *peer, p.h.id);
            return;
        case receiver_window::verdict::fresh:
            break;
    }
    if (inst.closing.load(std::memory_order_acquire)) {
        refuse_new(inst, *peer, p.h.id, now);
        return;
    }
    if (!inst.deliver(peer, p.h.id, p.payload)) {
        // Not confirmed: the sender retransmits when there is room.
        add(peer->ctrs.rx_queue_full);
        add(inst.ctrs.rx_queue_full);
        return;
    }
    peer->rwin.accept(p.h.id, now);
    if (std::optional<error> failure = message_accepted(inst, *peer, p.h.id)) {
        inst.fail(std::move(*failure));
    }
}

// Counts a confirmation of another run. One from an older run of the peer is also
// warned about (1st, 16th, 256th ...): it means the peer's clock stepped back; one
// that answers another run of this instance is what a peer still sends until it has
// heard of this run, which is not worth a warning.
void note_stale_incarnation(context::impl& inst, mdp_peer& peer, const wire::parsed& p, bool older_run)
{
    add(peer.ctrs.stale_incarnation);
    add(inst.ctrs.stale_incarnation);
    if (!older_run) {
        SPDLOG_LOGGER_DEBUG(inst.log,
                            "[receiver] confirmation from {} answers run {} of this instance, which is run {}",
                            to_string(peer.addr),
                            p.answers(),
                            inst.incarnation);
        return;
    }
    if (++peer.stale_inc_seen < peer.stale_inc_warn_at) {
        return;
    }
    peer.stale_inc_warn_at *= warning_repeat_factor;
    SPDLOG_LOGGER_WARN(inst.log,
                       "[receiver] dropped {} confirmations from {} of an older run: it announces incarnation {} and answers "
                       "{}, we know its incarnation {} and announce {}. A peer whose clock stepped back looks older than its "
                       "previous run: its confirmations are dropped until the old state is evicted (peer_heartbeat_timeout)",
                       peer.stale_inc_seen,
                       to_string(peer.addr),
                       p.cls == wire::pkt_class::closing ? p.closing_incarnation() : p.incarnation(),
                       p.answers(),
                       peer.peer_inc,
                       peer.my_inc);
}

// Applies the incarnation (`author`) and the run answered of a confirmation or closing notice: a greater
// incarnation is a new run of the peer, whose old state is dropped (its ended messages are published, the
// restart is logged and reported).
void observe_datagram(context::impl& inst,
                      const std::shared_ptr<mdp_peer>& peer,
                      const wire::parsed& p,
                      uint64_t author,
                      mdp_peer::observation& o,
                      std::chrono::steady_clock::time_point now)
{
    std::vector<sender_window::event> ended;
    o = peer->observe(author, p.answers(), ended);
    if (o.restarted) {
        add(peer->ctrs.peers_restarted);
        add(inst.ctrs.peers_restarted);
        SPDLOG_LOGGER_WARN(inst.log,
                           "[peers] {} started a new run (incarnation {} -> {}): {} message(s) to it ended without an answer, "
                           "what was received from its old run is forgotten",
                           to_string(peer->addr),
                           o.old_inc,
                           author,
                           ended.size());
    }
    if (!ended.empty()) {
        inst.publish_events(*peer, ended, now);
    }
    if (o.restarted && inst.cfg.on_peer_restarted) {
        inst.engine.outside([&] { inst.cfg.on_peer_restarted(peer->id, peer->addr); });
    }
}

// A closing notice: the peer is stopping. The ids it names ended as refused (known not delivered).
void handle_closing_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    const auto now = inst.rstate.now();
    mdp_peer::observation o;
    observe_datagram(inst, peer, p, p.closing_incarnation(), o, now);
    if (o.stale || o.foreign) {
        note_stale_incarnation(inst, *peer, p, o.stale);
        return;
    }
    std::vector<uint64_t> ids;
    p.for_each_refused([&](uint64_t id) { ids.push_back(id); });
    const auto [a, first] = peer->on_closing_notice(o, ids, now);
    if (first) {
        SPDLOG_LOGGER_INFO(inst.log, "[peers] {} is closing: new messages to it are refused", to_string(peer->addr));
    }
    if (a != nullptr) {
        inst.publish_events(*peer, a->events, now);
        if (a->ignored_entries != 0U) {
            add(peer->ctrs.confirmations_ignored, a->ignored_entries);
            add(inst.ctrs.confirmations_ignored, a->ignored_entries);
        }
    }
    inst.note_anomalies(*peer);
    // Tell the closing peer our watermark at once (see the sends).
    peer->hello_due.store(true, std::memory_order_relaxed);
}

void handle_confirm_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    const auto now = inst.rstate.now();
    // Whose confirmation is it, and which run of ours does it answer? A greater incarnation is
    // a new run of the peer; entries and the watermark count only when it answers our run.
    mdp_peer::observation o;
    observe_datagram(inst, peer, p, p.incarnation(), o, now);
    if (o.stale || o.foreign) {
        note_stale_incarnation(inst, *peer, p, o.stale);
        return;
    }
    if (!o.answered) {
        return; // the peer does not know this run of ours yet: a hello
    }
    std::vector<uint64_t>& entries = inst.rstate.entries;
    std::vector<wire::entry_view>& block_entries = inst.rstate.block_entries;
    entries.clear();
    block_entries.clear();
    // A blocks entry is as long as the bitmap of our message it reports on; one for a
    // message we know nothing about (settled meanwhile, never sent) cannot be sized and
    // ends the walk, the entries after it are not read (the receiver sends the one-word
    // entries first, and repeats what is still wanted).
    const auto walked = p.for_each_entry([&](uint64_t id) { return peer->block_count(id); },
                                         [&](const wire::entry_view& e) {
                                             if (e.type == wire::entry_blocks) {
                                                 block_entries.push_back(e);
                                             } else {
                                                 entries.push_back(e.word);
                                             }
                                         });
    if (walked != wire::walk::complete) {
        add(peer->ctrs.confirmations_ignored);
        add(inst.ctrs.confirmations_ignored);
    }
    // Consumer side (the peer sent the data): its watermark
    peer->rwin.on_watermark(p.watermark());
    // Producer side (we sent the data): what the peer says about our messages
    if (!entries.empty()) {
        const sender_window::actions& a = peer->on_entries(entries, now);
        inst.publish_events(*peer, a.events, now);
        if (a.ignored_entries != 0U) {
            add(peer->ctrs.confirmations_ignored, a.ignored_entries);
            add(inst.ctrs.confirmations_ignored, a.ignored_entries);
        }
        inst.note_anomalies(*peer);
    }
    for (const auto& e : block_entries) {
        const sender_window::actions& a = peer->on_block_entry(e, now);
        inst.publish_events(*peer, a.events, now);
        if (a.ignored_entries != 0U) {
            add(peer->ctrs.confirmations_ignored, a.ignored_entries);
            add(inst.ctrs.confirmations_ignored, a.ignored_entries);
        }
    }
}

endpoint from_msghdr(const msghdr* hdr)
{
    endpoint ep;
    ep.resize(hdr->msg_namelen);
    memcpy(ep.data(), hdr->msg_name, ep.size());

    return ep;
}

// What a well-formed datagram of a known class does for its peer.
void handle_for_peer(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    switch (p.cls) {
        case wire::pkt_class::data:
            if (p.h.flags == wire::flag_multipart) {
                handle_block_msg(inst, peer, p);
            } else {
                handle_data_msg(inst, peer, p);
            }
            break;
        case wire::pkt_class::closing:
            handle_closing_msg(inst, peer, p);
            break;
        default: // a confirmation or a heartbeat
            handle_confirm_msg(inst, peer, p);
            break;
    }
}

} // namespace

void handle_datagram(context::impl& inst, const endpoint& addr, std::span<const std::byte> datagram, bool truncated)
{
    const wire::parsed p = wire::parse(datagram, truncated, inst.cfg.checksum == checksum_mode::crc32c, inst.cfg.block_size);
    count_rx(inst.ctrs, p.cls, p.why, datagram.size());
    SPDLOG_LOGGER_TRACE(
        inst.log, "[receiver] rx {} bytes class {} from {}", datagram.size(), std::to_underlying(p.cls), to_string(addr));
    if (p.cls == wire::pkt_class::other) {
        return;
    }
    const auto& peer = peer_for(inst, addr, p, datagram.size());
    if (peer && p.cls != wire::pkt_class::malformed && !peer->blacklisted.load(std::memory_order_relaxed)) {
        handle_for_peer(inst, peer, p);
    }
}

namespace {

// A packet filter judges a received datagram: what remains to be done now.
void filter_rx(context::impl& inst, const endpoint& addr, std::span<const std::byte> datagram, bool truncated)
{
    auto now = std::chrono::steady_clock::now();
    const auto v = inst.cfg.filter(filter_direction::rx, addr, datagram);
    if (v.drop) {
        add(inst.ctrs.filter_rx_dropped);
        return;
    }
    buffer changed;
    if (v.corrupt_bit >= 0 && static_cast<uint64_t>(v.corrupt_bit) < datagram.size() * wire::bits_per_byte) {
        changed = wire::flip_bit(datagram, v.corrupt_bit);
        datagram = changed.cspan();
        add(inst.ctrs.filter_corrupted);
    }
    auto& held = inst.rstate.held;
    const auto later = [&](std::chrono::microseconds d) {
        if (held.size() >= inst.cfg.max_rx_held_datagrams) {
            add(inst.ctrs.filter_rx_dropped);
            return;
        }
        held.emplace(now + d, receiver_state::held_datagram{ .addr = addr, .datagram = buffer(datagram) });
        add(inst.ctrs.filter_delayed);
    };
    if (v.duplicate) {
        add(inst.ctrs.filter_duplicated);
        if (v.duplicate_delay.count() > 0) {
            later(v.duplicate_delay);
        } else {
            handle_datagram(inst, addr, datagram, truncated);
        }
    }
    if (v.delay.count() > 0) {
        later(v.delay);
    } else {
        handle_datagram(inst, addr, datagram, truncated);
    }
}

// Datagrams a packet filter held back and that are due, handled now; how many.
size_t release_held(context::impl& inst)
{
    auto& held = inst.rstate.held;
    const auto now = std::chrono::steady_clock::now();
    if (held.empty() || held.begin()->first > now) {
        return 0;
    }
    const std::scoped_lock lock(inst.engine);
    inst.rstate.call_time = now;
    size_t released = 0;
    while (!held.empty() && held.begin()->first <= now) {
        const auto h = std::move(held.begin()->second);
        held.erase(held.begin());
        handle_datagram(inst, h.addr, h.datagram.cspan(), false);
        released++;
    }
    return released;
}

// The length of each datagram of a message that the kernel joined (the last one may be shorter); 0 when it is one datagram.
size_t coalesced_length(msghdr& message)
{
    for (cmsghdr* c = CMSG_FIRSTHDR(&message); c != nullptr; c = CMSG_NXTHDR(&message, c)) {
        if (c->cmsg_level == IPPROTO_UDP && c->cmsg_type == UDP_GRO) {
            int length = 0;
            std::memcpy(&length, CMSG_DATA(c), sizeof(length));
            return length > 0 ? static_cast<size_t>(length) : 0;
        }
    }
    return 0;
}

// Handles the messages of one call; returns the datagrams they held.
size_t handle_rcvd_msgs(context::impl& inst, size_t rcvd_count)
{
    size_t datagrams = 0;
    size_t unanswered = 0; // handled since the last round of sends
    for (size_t i = 0; i < rcvd_count; i++) {
        struct mmsghdr* msg = &inst.rstate.messages[i];

        const endpoint addr = from_msghdr(&msg->msg_hdr);
        const size_t length = msg->msg_len;
        const bool cut = (static_cast<unsigned>(msg->msg_hdr.msg_flags) & static_cast<unsigned>(MSG_TRUNC)) != 0;
        size_t each = inst.rstate.coalescing ? coalesced_length(msg->msg_hdr) : 0;
        if (each == 0 || each > length) {
            each = length;
        }
        const size_t held_by_it = each < length ? (length + each - 1) / each : 1;
        datagrams += held_by_it;
        add(inst.io_ctrs.recvmmsg_datagrams, held_by_it);
        size_t offset = 0;
        bool more = true; // once for an empty datagram too
        while (more) {
            const size_t own = std::min(each, length - offset);
            const auto datagram = inst.rstate.slot(i).subspan(offset, std::min(own, inst.rstate.datagram_size));
            const bool truncated = cut || own > inst.rstate.datagram_size;
            if (inst.cfg.filter) {
                filter_rx(inst, addr, datagram, truncated);
            } else {
                handle_datagram(inst, addr, datagram, truncated);
            }
            offset += own;
            more = offset < length;
        }
        msg->msg_hdr.msg_namelen = sizeof(inst.rstate.addrs[i]);
        if (inst.rstate.coalescing) {
            msg->msg_hdr.msg_controllen = inst.rstate.controls[i].raw.size();
        }

        msg->msg_hdr.msg_flags = 0;
        msg->msg_len = 0;
        unanswered += held_by_it;
        if (unanswered >= receiver_state::datagrams_between_sends && i + 1 < rcvd_count) {
            unanswered = 0;
            const auto now = std::chrono::steady_clock::now();
            send_round(inst, now);
            // What the rest of the call is stamped with is not older than a round that may have sent again.
            inst.rstate.call_time = now;
            inst.wake_consumers();
        }
    }
    return datagrams;
}

// config::receive_gather_pause: while small data datagrams come fast the engine makes no further receive call for a
// while, so that they collect in the socket buffer. Without it an engine that keeps up takes what one send of the peer
// brought in a call and answers each, and the more calls and confirmations cost both ends more than the pause does.
// Longer datagrams are not waited for (their bytes cost more than their calls), nor are few: with little in flight the
// next datagrams come only after what was taken is answered. Confirmations alone start no pause: a side that only sends
// is not held up.
void receive_gather(context::impl& inst)
{
    receiver_state& rstate = inst.rstate;
    const auto now = std::chrono::steady_clock::now();
    const auto cycle = now - rstate.gathered_at;
    rstate.gathered_at = now;
    const uint64_t packets = inst.ctrs.rx_data_packets.load(std::memory_order_relaxed);
    const uint64_t bytes = inst.ctrs.rx_data_bytes.load(std::memory_order_relaxed);
    const uint64_t came = packets - rstate.gathered_packets;
    const uint64_t came_bytes = bytes - rstate.gathered_bytes;
    rstate.gathered_packets = packets;
    rstate.gathered_bytes = bytes;
    if (receiver_state::gathers(came, came_bytes, cycle)) {
        rstate.receive_after = now + inst.cfg.receive_gather_pause;
    }
}

} // namespace

size_t receive_step(context::impl& inst)
{
    const size_t released = inst.rstate.held.empty() ? 0 : release_held(inst);
    const bool gathering = inst.cfg.receive_gather_pause.count() > 0;
    if (gathering && std::chrono::steady_clock::now() < inst.rstate.receive_after) {
        return released;
    }
    const int r = recvmmsg(inst.sock.native_handle(),
                           inst.rstate.messages.data(),
                           static_cast<unsigned int>(inst.rstate.slots),
                           MSG_DONTWAIT,
                           nullptr);
    // After stop() the socket is shut down: recvmmsg() then returns an empty
    // datagram (or 0); neither is traffic.
    if (inst.stopping()) {
        return released;
    }
    if (r <= 0) {
        const int err = errno;
        if (r == 0 || err == EAGAIN || err == EWOULDBLOCK || err == EINTR) {
            return released;
        }
        const std::scoped_lock lock(inst.engine);
        inst.fail({
            .code = error_code::receive_failed,
            .sys_errno = err,
            .message = "recvmmsg() failed: " + std::generic_category().message(err),
        });
        return released;
    }

    const std::scoped_lock lock(inst.engine);
    if (inst.rstate.clock_per_call) {
        inst.rstate.call_time = std::chrono::steady_clock::now();
    }
    add(inst.io_ctrs.recvmmsg_calls);
    const size_t datagrams = handle_rcvd_msgs(inst, static_cast<size_t>(r));
    if (gathering) {
        receive_gather(inst);
    }
    return released + datagrams;
}

} // namespace mdp
