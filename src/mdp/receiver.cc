#include "receiver.h"

#include "instance.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

using namespace mdp;

static void peer_consume_confirmations(context::impl& inst,
                                       const std::shared_ptr<mdp_peer>& peer,
                                       const std::vector<uint64_t>& entries);

// Counts a datagram for the peer it came from, creating the peer for well-formed
// datagrams only: a malformed datagram is attributed to a peer that exists.
static std::shared_ptr<mdp_peer> peer_for(context::impl& inst, const endpoint& addr, const wire::parsed& p, size_t len)
{
    std::shared_ptr<mdp_peer> peer;
    if (p.cls == pkt_class::malformed) {
        peer = inst.peers.get_peer_by_addr(addr);
        if (peer) {
            count_rx(peer->ctrs, p.cls, p.why, len);
        }
        return peer;
    }
    bool created = false;
    peer = inst.peers.get_or_create_peer(addr, &created);
    if (created) {
        SPDLOG_LOGGER_INFO(inst.log, "[peers] new peer {}", to_string(addr));
    }
    peer->last_rx_ns.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    count_rx(peer->ctrs, p.cls, p.why, len);
    return peer;
}

static void handle_data_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    inst.deliver(peer, p.h.id, buffer(p.payload));
    peer->push_confirmation(p.h.id);
}

static void handle_confirm_msg(context::impl& inst, const std::shared_ptr<mdp_peer>& peer, const wire::parsed& p)
{
    std::vector<uint64_t> entries(p.entry_count());
    for (size_t i = 0; i < entries.size(); i++) {
        entries[i] = p.entry(i);
    }
    // Producer side (data message sender)
    peer_consume_confirmations(inst, peer, entries);
    // Consumer side (data message receiver)
    peer->peers_complete_confirmed_msg_id.store(p.watermark(), std::memory_order_relaxed);
}

static endpoint from_msghdr(const msghdr* hdr)
{
    endpoint ep;
    ep.resize(hdr->msg_namelen);
    memcpy(ep.data(), hdr->msg_name, ep.size());

    return ep;
}

static void handle_datagram(context::impl& inst, const endpoint& addr, std::span<const std::byte> datagram, bool truncated)
{
    wire::parsed p = wire::parse(datagram, truncated, inst.cfg.checksum == checksum_mode::crc32);
    count_rx(inst.ctrs, p.cls, p.why, datagram.size());
    SPDLOG_LOGGER_TRACE(inst.log, "[receiver] rx {} bytes class {} from {}", datagram.size(), (int)p.cls, to_string(addr));
    if (p.cls == pkt_class::other) {
        return;
    }
    auto peer = peer_for(inst, addr, p, datagram.size());
    if (!peer || p.cls == pkt_class::malformed || peer->blacklisted.load(std::memory_order_relaxed)) {
        return;
    }
    if (p.cls == pkt_class::data) {
        handle_data_msg(inst, peer, p);
    } else {
        handle_confirm_msg(inst, peer, p);
    }
}

static void peer_consume_confirmations(context::impl& inst,
                                       const std::shared_ptr<mdp_peer>& peer,
                                       const std::vector<uint64_t>& entries)
{
    for (uint64_t entry : entries) {
        if (wire::entry_type(entry) != wire::entry_received) {
            continue;
        }
        uint64_t confirm_msg_id = wire::entry_id(entry);
        add(peer->ctrs.messages_confirmed_received);
        add(inst.ctrs.messages_confirmed_received);
        if (peer->mark_received(confirm_msg_id)) {
            inst.push_event(event_type::received_by_peer, peer->id, confirm_msg_id);
        }

        // update complete_confirmed_msg_id
        // stub: the correct value is the smallest pending id - 1
        if (peer->complete_confirmed_msg_id.load(std::memory_order_relaxed) < confirm_msg_id) {
            peer->complete_confirmed_msg_id.store(confirm_msg_id, std::memory_order_relaxed);
        }
    }
}

static void handle_rcvd_msgs(mdp::context::impl& inst, int rcvd_count)
{
    int i;
    for (i = 0; i < rcvd_count; i++) {
        struct mmsghdr* msg = &inst.rstate.messages[i];

        endpoint addr = from_msghdr(&msg->msg_hdr);
        handle_datagram(inst, addr, inst.rstate.slot(i).first(msg->msg_len), (msg->msg_hdr.msg_flags & MSG_TRUNC) != 0);
        msg->msg_hdr.msg_namelen = sizeof(inst.rstate.addrs[i]);

        msg->msg_hdr.msg_flags = 0;
        msg->msg_len = 0;
    }
}

static void receiver_thread_task(mdp::context::impl& inst)
{
    /* Blocking recv. */
    int r = recvmmsg(inst.sock.native_handle(), &inst.rstate.messages[0], MAX_MSG, MSG_WAITFORONE, NULL);
    // After stop() the socket is shut down: recvmmsg() then returns an empty
    // datagram (or 0); neither is traffic.
    if (inst.stopping()) {
        return;
    }
    if (r <= 0) {
        int err = errno;
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return;
        }
        inst.fail({ mdp::error_code::receive_failed, err, "recvmmsg() failed: " + std::string(strerror(err)) });
        return;
    }

    add(inst.io_ctrs.recvmmsg_calls);
    add(inst.io_ctrs.recvmmsg_datagrams, r);
    handle_rcvd_msgs(inst, r);
}

void receiver_thread_loop(mdp::context::impl& inst)
{
    while (!inst.stopping()) {
        receiver_thread_task(inst);
    }
}
