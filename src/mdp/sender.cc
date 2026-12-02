#include "sender.h"

#include "instance.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

using namespace std::chrono_literals;

// Prepares one datagram slot; returns where the caller writes the payload (the
// checksum is stored just before sending).
std::byte* sstate_prepare_msg(sender_state& sstate,
                              const mdp::endpoint& addr,
                              uint32_t size,
                              uint8_t flags,
                              uint64_t id,
                              tx_tag tag)
{
    if (sstate.msg_count >= sstate.messages_capacity) {
        return nullptr;
    }

    if (size > static_cast<uint32_t>(sstate.payload_max_size)) {
        // Not implemented
        return nullptr;
    }

    int slot = sstate.msg_count;
    struct mmsghdr* msg = &(sstate.messages[slot]);

    // fill UDP destination address
    // TODO: Lifetime of the peer and address
    msg->msg_hdr.msg_name = (void*)addr.data(); // TODO: Lifetime
    msg->msg_hdr.msg_namelen = addr.size();

    mdp::wire::header h;
    h.flags = flags;
    h.id = id;
    h.size = size;
    mdp::wire::encode_header(h, sstate.header_of(slot));

    sstate.iovecs[slot].payload_iovec.iov_len = size;
    sstate.tags[slot] = tag;
    sstate.msg_count++;

    return sstate.payload_area(slot).data();
}

std::byte* sstate_prepare_data_msg(sender_state& sstate, mdp_peer& peer, uint32_t size, uint64_t msg_id)
{
    return sstate_prepare_msg(sstate, peer.addr, size, 0, msg_id, tx_tag{ pkt_class::data, &peer, 0 });
}

std::byte* sstate_prepare_service_msg(sender_state& sstate, const mdp::endpoint& addr, uint8_t type, uint32_t size, tx_tag tag)
{
    return sstate_prepare_msg(sstate, addr, size, mdp::wire::flag_service | type, 0, tag);
}

// Stores the checksum of every prepared datagram.
static void sstate_seal(mdp::context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    bool enabled = inst.cfg.checksum == mdp::checksum_mode::crc32;
    for (int i = 0; i < sstate.msg_count; i++) {
        mdp::wire::seal(sstate.header_of(i),
                        std::span<const std::byte>(static_cast<const std::byte*>(sstate.iovecs[i].payload_iovec.iov_base),
                                                   sstate.iovecs[i].payload_iovec.iov_len),
                        enabled);
    }
}

// Entries of one peer into confirmation datagrams (each carries the watermark);
// the caller made sure there are enough free slots.
static void sstate_prepare_confirmations(sender_state& sstate,
                                         mdp_peer& peer,
                                         uint64_t watermark,
                                         const std::vector<mdp::receiver_window::entry_out>& entries)
{
    size_t next = 0;
    while (next < entries.size()) {
        size_t n = std::min<size_t>(entries.size() - next, sstate.msg_confirms_capacity);
        uint32_t repeats = 0;
        std::vector<uint64_t> words;
        words.reserve(n);
        for (size_t i = next; i < next + n; i++) {
            words.push_back(entries[i].word);
            repeats += entries[i].repeat ? 1 : 0;
        }
        uint32_t size = static_cast<uint32_t>((n + 1) * sizeof(uint64_t));
        std::byte* out = sstate_prepare_service_msg(
            sstate, peer.addr, mdp::wire::service_confirmation, size, tx_tag{ pkt_class::confirmation, &peer, repeats });
        if (out == nullptr) {
            return;
        }
        mdp::wire::encode_confirmation(std::span<std::byte>(out, size), watermark, words);
        next += n;
    }
}

static void sstate_prepare_heartbeat(mdp::context::impl& inst, mdp_peer& peer, uint64_t watermark)
{
    std::byte* out = sstate_prepare_service_msg(
        inst.sstate, peer.addr, mdp::wire::service_confirmation, sizeof(uint64_t), tx_tag{ pkt_class::heartbeat, &peer, 0 });
    if (out != nullptr) {
        mdp::wire::encode_confirmation(std::span<std::byte>(out, sizeof(uint64_t)), watermark, {});
    }
}

// The confirmations that are due for the peer, or a heartbeat when the last
// service packet is older than the heartbeat delay.
static void sender_prepare_service_messages(mdp::context::impl& inst, mdp_peer& peer, mdp::time_point now)
{
    sender_state& sstate = inst.sstate;
    uint64_t watermark;
    {
        std::lock_guard<std::mutex> lock(peer.mtx);
        watermark = peer.swin.watermark();
    }
    inst.note_anomalies(peer);

    // At most 32 datagrams of entries per peer per round, the peer lock taken
    // for one datagram at a time so that the receiver thread is not starved.
    bool any = false;
    for (int i = 0; i < 32 && sstate.msg_count < sstate.messages_capacity; i++) {
        std::vector<mdp::receiver_window::entry_out> entries;
        {
            std::lock_guard<std::mutex> lock(peer.mtx);
            entries = peer.rwin.poll(now, sstate.msg_confirms_capacity);
        }
        if (entries.empty()) {
            break;
        }
        any = true;
        sstate_prepare_confirmations(sstate, peer, watermark, entries);
    }
    if (any) {
        peer.last_heartbeat_sent = now;
    } else if (sstate.msg_count < sstate.messages_capacity && peer.last_heartbeat_sent + inst.cfg.peer_heartbeat_delay <= now) {
        sstate_prepare_heartbeat(inst, peer, watermark);
        peer.last_heartbeat_sent = now;
    }
}

// Moves what has to be transmitted into the datagram batch: retransmissions that
// are due and messages queued by send(), a few per peer per round.
static void sender_prepare_data_messages(mdp::context::impl& inst, mdp_peer& peer, mdp::time_point now)
{
    sender_state& sstate = inst.sstate;
    int room = sstate.messages_capacity - sstate.msg_count;
    if (room <= 0) {
        return;
    }
    std::vector<mdp_peer::tx_item> items;
    std::vector<mdp::sender_window::event> events;
    peer.collect_tx(now, std::min(room, 32), inst.cfg.max_enqueued_packets, items, events);
    inst.publish_events(peer, events);
    inst.note_anomalies(peer);
    for (auto& m : items) {
        std::byte* data = sstate_prepare_data_msg(sstate, peer, static_cast<uint32_t>(m.payload->size()), m.id);
        if (data) {
            memcpy(data, m.payload->data(), m.payload->size());
            sstate.tags[sstate.msg_count - 1].retransmission = m.retransmission;
        }
    }
}

static void sender_send_messages(mdp::context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    if (sstate.msg_count == 0) {
        std::this_thread::sleep_for(1ms); // TODO: Look for a better way :)
        return;
    }

    sstate_seal(inst);
    sstate.msg_sent = 0;
    // Send packets
    while (sstate.msg_sent < sstate.msg_count) {
        if (inst.stopping()) {
            return;
        }
        int r = sendmmsg(
            inst.sock.native_handle(), sstate.messages.data() + sstate.msg_sent, sstate.msg_count - sstate.msg_sent, 0);
        if (r <= 0) {
            int err = errno;
            SPDLOG_LOGGER_DEBUG(inst.log, "[sender] sendmmsg(): r={}, errno={} ({})", r, err, strerror(err));

            if (err == EAGAIN || err == EWOULDBLOCK || err == EINTR || err == ECONNREFUSED) {
                continue;
            }

            SPDLOG_LOGGER_ERROR(inst.log, "[sender] sendmmsg() failed, stopping the instance");
            inst.fail({ mdp::error_code::send_failed, err, "sendmmsg() failed: " + std::string(strerror(err)) });
            return;
        }
        add(inst.io_ctrs.sendmmsg_calls);
        add(inst.io_ctrs.sendmmsg_datagrams, r);
        SPDLOG_LOGGER_TRACE(inst.log, "[sender] sendmmsg() sent {} of {}", r, sstate.msg_count - sstate.msg_sent);

        // Count the sent datagrams by class, for the instance and for the peer
        for (int i = sstate.msg_sent; i < sstate.msg_sent + r; i++) {
            struct mmsghdr* msg = &sstate.messages[i];
            const tx_tag& tag = sstate.tags[i];
            count_tx(inst.ctrs, tag.cls, msg->msg_len);
            if (tag.peer) {
                count_tx(tag.peer->ctrs, tag.cls, msg->msg_len);
            }
            if (tag.retransmission) {
                add(inst.ctrs.retransmissions_data);
                if (tag.peer) {
                    add(tag.peer->ctrs.retransmissions_data);
                }
            }
            if (tag.retransmitted_entries) {
                add(inst.ctrs.retransmissions_confirmation, tag.retransmitted_entries);
                if (tag.peer) {
                    add(tag.peer->ctrs.retransmissions_confirmation, tag.retransmitted_entries);
                }
            }
            msg->msg_hdr.msg_flags = 0;
            msg->msg_len = 0;
        }

        sstate.msg_sent += r;
    }
}

static void sender_thread_task(mdp::context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    sstate.msg_count = 0;
    auto now = std::chrono::steady_clock::now();

    auto peers = inst.peers.get_all_peers();
    for (auto& peer : peers) {
        if (peer->id_exhausted.load(std::memory_order_relaxed)) {
            inst.fail(
                { mdp::error_code::id_space_exhausted, 0, "message ids to " + mdp::to_string(peer->addr) + " passed 2^53" });
            return;
        }
    }

    // First - confirmations
    for (auto& peer : peers) {
        if (!peer->blacklisted.load(std::memory_order_relaxed)) {
            sender_prepare_service_messages(inst, *peer, now);
        }
    }

    // Next - the messages queued by send() and retransmissions
    for (auto& peer : peers) {
        if (!peer->blacklisted.load(std::memory_order_relaxed)) {
            sender_prepare_data_messages(inst, *peer, now);
        }
    }

    sender_send_messages(inst);
}

void sender_thread_loop(mdp::context::impl& inst)
{
    while (!inst.stopping()) {
        sender_thread_task(inst);
    }
}
