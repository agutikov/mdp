#include "receiver.h"

#include "instance.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

// A datagram's class (see mdp/stats.h) from its header and length.
rx_kind classify_rx(const mdp_msg_header* h, size_t len)
{
    if (len < sizeof(mdp_msg_header)) {
        return { pkt_class::malformed, malformed_reason::short_header };
    }
    size_t payload = len - sizeof(mdp_msg_header);
    if ((h->get_flags() & MDP_MSG_FLAG_SERVICE) == 0) {
        if (h->msg_size_bytes > payload) {
            return { pkt_class::malformed, malformed_reason::size_exceeds_datagram };
        }
        return { pkt_class::data, malformed_reason::none };
    }
    if ((h->get_flags() & MDP_MSG_FLAG_SERVICE_CONFIRMATION) != MDP_MSG_FLAG_SERVICE_CONFIRMATION) {
        return { pkt_class::other, malformed_reason::none };
    }
    if (h->msg_size_bytes > payload) {
        return { pkt_class::malformed, malformed_reason::size_exceeds_datagram };
    }
    if (h->msg_size_bytes < sizeof(uint64_t) || h->msg_size_bytes % sizeof(uint64_t) != 0) {
        return { pkt_class::malformed, malformed_reason::confirmation_size };
    }
    return { h->msg_size_bytes == sizeof(uint64_t) ? pkt_class::heartbeat : pkt_class::confirmation, malformed_reason::none };
}

static std::shared_ptr<mdp_peer> peer_for(mdp::context::impl& inst, const mdp::endpoint& addr, rx_kind kind, size_t len)
{
    bool created = false;
    auto peer = inst.peers.get_or_create_peer(addr, &created);
    if (created) {
        MDP_LOG(inst.log, mdp::log_level::info, "peers", "new peer %s", mdp::to_string(addr).c_str());
    }
    peer->last_rx_ns.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    count_rx(peer->ctrs, kind.cls, kind.why, len);
    return peer;
}

void handle_data_msg(mdp::context::impl& inst,
                     const mdp_msg_header* mdp_msg,
                     const mdp::endpoint& peer_addr,
                     const iovec* payload_iovec,
                     rx_kind kind,
                     size_t len)
{
    auto peer = peer_for(inst, peer_addr, kind, len);

    if (peer->blacklisted.load(std::memory_order_relaxed)) {
        return;
    }

    std::vector<std::byte> payload(mdp_msg->msg_size_bytes);
    memcpy(payload.data(), payload_iovec->iov_base, payload.size());
    if (kind.cls == pkt_class::data) {
        inst.deliver(peer, mdp_msg->get_id(), std::move(payload));
    }

    peer->push_confirmation(mdp_msg->flags_and_id);
}

void peer_consume_confirmations(mdp::context::impl& inst,
                                std::shared_ptr<mdp_peer> peer,
                                const uint64_t* confirms,
                                int conf_number)
{
    for (int i = 0; i < conf_number; i++) {

        if ((confirms[i] & MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED)) == MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED)) {

            uint64_t confirm_msg_id = MDP_GET_ID(confirms[i]);
            add(peer->ctrs.messages_confirmed_received);
            add(inst.ctrs.messages_confirmed_received);
            // TODO: confirm message delivery (delete transmission)
            if (peer->mark_received(confirm_msg_id)) {
                inst.push_event(mdp::event_type::received_by_peer, peer->id, confirm_msg_id);
            }

            // update complete_confirmed_msg_id
            // TODO: stub implementation - correct is getting min id of pending data messages (no pending data messages
            // implemented)
            if (peer->complete_confirmed_msg_id.load(std::memory_order_relaxed) < confirm_msg_id) {
                peer->complete_confirmed_msg_id.store(confirm_msg_id, std::memory_order_relaxed);
            }
        }
    }
}

void handle_confirm_msg(mdp::context::impl& inst,
                        const mdp_msg_header* mdp_msg,
                        const mdp::endpoint& peer_addr,
                        const iovec* payload_iovec,
                        rx_kind kind,
                        size_t len)
{
    uint64_t* confirms = (uint64_t*)payload_iovec->iov_base;
    int conf_number = mdp_msg->msg_size_bytes / sizeof(uint64_t) - 1;

    auto peer = peer_for(inst, peer_addr, kind, len);
    if (peer->blacklisted.load(std::memory_order_relaxed)) {
        return;
    }

    if (conf_number > 0) {
        // Producer side (data message sender)
        peer_consume_confirmations(inst, peer, confirms + 1, conf_number);
    }
    // Consumer side (data message receiver)
    peer->peers_complete_confirmed_msg_id.store(*confirms, std::memory_order_relaxed);
}

void handle_service_msg(mdp::context::impl& inst,
                        const mdp_msg_header* mdp_msg,
                        const mdp::endpoint& peer_addr,
                        const iovec* payload_iovec,
                        rx_kind kind,
                        size_t len)
{
    if ((mdp_msg->get_flags() & MDP_MSG_FLAG_SERVICE_CONFIRMATION) == MDP_MSG_FLAG_SERVICE_CONFIRMATION) {
        handle_confirm_msg(inst, mdp_msg, peer_addr, payload_iovec, kind, len);
    }
}

mdp::endpoint from_msghdr(const msghdr* hdr)
{
    mdp::endpoint ep;
    ep.resize(hdr->msg_namelen);
    memcpy(ep.data(), hdr->msg_name, ep.size());

    return ep;
}

void handle_rcvd_msg(mdp::context::impl& inst, const mmsghdr* msg, size_t length)
{

    mdp::endpoint peer_addr = from_msghdr(&msg->msg_hdr);

    const mdp_msg_header* mdp_msg = (const mdp_msg_header*)msg->msg_hdr.msg_iov->iov_base;

    iovec* payload_iovec = &msg->msg_hdr.msg_iov[1];

    // Malformed datagrams are counted by reason and then handled as before.
    rx_kind kind = classify_rx(mdp_msg, length);
    count_rx(inst.ctrs, kind.cls, kind.why, length);
    MDP_TRACE_LOG(
        inst.log, "receiver", "rx %zu bytes class %d from %s", length, (int)kind.cls, mdp::to_string(peer_addr).c_str());

    if ((mdp_msg->get_flags() & MDP_MSG_FLAG_SERVICE) == 0) {
        handle_data_msg(inst, mdp_msg, peer_addr, payload_iovec, kind, length);
    } else {
        handle_service_msg(inst, mdp_msg, peer_addr, payload_iovec, kind, length);
    }
}

static void handle_rcvd_msgs(mdp::context::impl& inst, int rcvd_count)
{
    int i;
    for (i = 0; i < rcvd_count; i++) {
        struct mmsghdr* msg = &inst.rstate.messages[i];
        /* char *buf = msg->msg_hdr.msg_iov->iov_base; */

        handle_rcvd_msg(inst, msg, msg->msg_len);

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
