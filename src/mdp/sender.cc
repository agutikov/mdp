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

// Do not check if will fit messages, expect caller will not try to send more than allowed
void sstate_prepare_confirmations(sender_state& sstate,
                                  const mdp::endpoint& addr,
                                  uint64_t complete_confirmed_msg_id,
                                  const std::vector<uint64_t>& confirmations,
                                  mdp_peer* peer,
                                  bool retransmission)
{
    auto conf_it = confirmations.begin();
    auto end = confirmations.end();
    int pending_confirms_count = confirmations.size();

    while (conf_it != end && sstate.msg_count < sstate.messages_capacity) {

        int this_msg_conf_capacity = sstate.msg_confirms_capacity;
        if (pending_confirms_count < sstate.msg_confirms_capacity) {
            this_msg_conf_capacity = pending_confirms_count;
        }

        uint32_t size = (this_msg_conf_capacity + 1) * sizeof(uint64_t);

        tx_tag tag{ pkt_class::confirmation, peer, retransmission ? static_cast<uint32_t>(this_msg_conf_capacity) : 0u };
        std::byte* out = sstate_prepare_service_msg(sstate, addr, mdp::wire::service_confirmation, size, tag);
        if (out == nullptr) {
            break;
        }

        // The watermark and the table of confirmations
        auto first = conf_it;
        conf_it += this_msg_conf_capacity;
        mdp::wire::encode_confirmation(std::span<std::byte>(out, size),
                                       complete_confirmed_msg_id,
                                       std::span<const uint64_t>(&*first, this_msg_conf_capacity));

        pending_confirms_count -= this_msg_conf_capacity;
    }
}

bool sstate_prepare_peer_first_confirm_msgs(mdp::context::impl& inst, std::shared_ptr<mdp_peer> peer)
{
    sender_state& sstate = inst.sstate;
    std::vector<uint64_t> confirmations_to_send = peer->get_first_confirmations_portion();

    if (!confirmations_to_send.empty()) {
        sstate_prepare_confirmations(sstate,
                                     peer->addr,
                                     peer->complete_confirmed_msg_id.load(std::memory_order_relaxed),
                                     confirmations_to_send,
                                     peer.get(),
                                     false);

        if (!peer->add_pending_confirmations(confirmations_to_send)) {
            sstate.confirmations_overflow = true;
        }

        return true;
    }

    return false;
}

bool sstate_prepare_peer_confirm_msgs(mdp::context::impl& inst, std::shared_ptr<mdp_peer> peer)
{
    sender_state& sstate = inst.sstate;
    std::vector<uint64_t> confirmations_to_send = peer->get_confirmations_to_send();

    if (!confirmations_to_send.empty()) {
        sstate_prepare_confirmations(sstate,
                                     peer->addr,
                                     peer->complete_confirmed_msg_id.load(std::memory_order_relaxed),
                                     confirmations_to_send,
                                     peer.get(),
                                     true);

        return true;
    }

    return false;
}

bool sstate_prepare_peer_heartbeat_msg(mdp::context::impl& inst, std::shared_ptr<mdp_peer> peer)
{
    sender_state& sstate = inst.sstate;
    if (peer->last_heartbeat_sent + inst.cfg.peer_heartbeat_delay > std::chrono::steady_clock::now()) {
        return false;
    }

    std::byte* out = sstate_prepare_service_msg(
        sstate, peer->addr, mdp::wire::service_confirmation, sizeof(uint64_t), tx_tag{ pkt_class::heartbeat, peer.get(), 0 });
    if (out == nullptr) {
        return false;
    }

    mdp::wire::encode_confirmation(
        std::span<std::byte>(out, sizeof(uint64_t)), peer->complete_confirmed_msg_id.load(std::memory_order_relaxed), {});

    return true;
}

void sstate_prepare_peer_confirms(mdp::context::impl& inst, std::shared_ptr<mdp_peer> peer)
{
    peer->trim_confirmations();

    if (sstate_prepare_peer_first_confirm_msgs(inst, peer) || sstate_prepare_peer_confirm_msgs(inst, peer) ||
        sstate_prepare_peer_heartbeat_msg(inst, peer)) {
        peer->last_heartbeat_sent = std::chrono::steady_clock::now();
    }
}

static void sender_prepare_service_messages(mdp::context::impl& inst)
{
    auto all_peers = inst.peers.get_all_peers();

    for (auto peer : all_peers) {
        if (peer->blacklisted.load(std::memory_order_relaxed)) {
            continue;
        }
        sstate_prepare_peer_confirms(inst, peer);
    }
}

// Moves messages queued by send() into the datagram batch, a few per peer per
// round.
static void sender_prepare_data_messages(mdp::context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    std::vector<mdp_peer::queued_message> batch;
    for (auto& peer : inst.peers.get_all_peers()) {
        if (peer->blacklisted.load(std::memory_order_relaxed)) {
            continue;
        }
        int room = sstate.messages_capacity - sstate.msg_count;
        if (room <= 0) {
            break;
        }
        batch.clear();
        peer->pop_queued(batch, std::min(room, 32));
        for (auto& m : batch) {
            std::byte* data = sstate_prepare_data_msg(sstate, *peer, static_cast<uint32_t>(m.payload->size()), m.id);
            if (data) {
                memcpy(data, m.payload->data(), m.payload->size());
            }
            peer->mark_sent(m.id);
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

    // First - put confirmations into packets buffer
    sender_prepare_service_messages(inst);

    if (sstate.confirmations_overflow) {
        inst.fail(
            { mdp::error_code::confirmations_overflow, 0, "confirmations are not trimming: over 1000000 pending for a peer" });
        return;
    }

    // Next - put the messages queued by send() into packets buffer
    sender_prepare_data_messages(inst);

    sender_send_messages(inst);

    // std::this_thread::sleep_for(1s);
}

void sender_thread_loop(mdp::context::impl& inst)
{
    while (!inst.stopping()) {
        sender_thread_task(inst);
    }
}
