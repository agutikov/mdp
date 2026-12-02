#include "sender.h"

#include "instance.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

void* sstate_prepare_msg(sender_state& sstate, const mdp::endpoint& addr, uint32_t size, uint64_t flags_and_id, tx_tag tag)
{
    if (sstate.msg_count >= sstate.messages_capacity) {
        return nullptr;
    }

    if (size > static_cast<uint32_t>(sstate.payload_max_size)) {
        // Not implemented
        return nullptr;
    }

    // get message pointer
    struct mmsghdr* msg = &(sstate.messages[sstate.msg_count]);

    // fill UDP destination address
    // TODO: Lifetime of the peer and address
    msg->msg_hdr.msg_name = (void*)addr.data(); // TODO: Lifetime
    msg->msg_hdr.msg_namelen = addr.size();

    // fill MDP message header
    mdp_msg_header* h = &sstate.headers[sstate.msg_count];
    h->flags_and_id = flags_and_id;
    h->msg_size_bytes = size;
    h->multipart_msg_block_seq_num = 0;
    h->crc32 = 0xCCCCCCCC; // not implemented

    // header iovec is already filled in sender_state constructor
    mdp_iovecs* iov = &sstate.iovecs[sstate.msg_count];
    iov->payload_iovec.iov_len = size;

    sstate.tags[sstate.msg_count] = tag;
    sstate.msg_count++;

    return iov->payload_iovec.iov_base;
}

void* sstate_prepare_data_msg(sender_state& sstate, const mdp::endpoint& addr, uint32_t size, int64_t msg_id)
{
    // TODO: msg_id >>>>> peer->last_sended_msg_id
    return sstate_prepare_msg(sstate, addr, size, msg_id, tx_tag{ pkt_class::data, nullptr, 0 });
}

void* sstate_prepare_service_msg(sender_state& sstate, const mdp::endpoint& addr, uint8_t flags, uint32_t size, tx_tag tag)
{
    return sstate_prepare_msg(sstate, addr, size, MDP_MSG_FLAGS(MDP_MSG_FLAG_SERVICE | flags), tag);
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
        uint64_t* confirms = (uint64_t*)sstate_prepare_service_msg(sstate, addr, MDP_MSG_FLAG_SERVICE_CONFIRMATION, size, tag);
        if (confirms == nullptr) {
            break;
        }

        // Also send complete_confirmed_msg_id
        *confirms++ = complete_confirmed_msg_id;

        // Fill MDP table of confirmations
        for (int confirms_count = 0; conf_it != end && confirms_count < this_msg_conf_capacity; conf_it++, confirms_count++) {
            *confirms++ = *conf_it;
        }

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
    if (peer->last_heartbeat_sent + heartbeat_period > std::chrono::steady_clock::now()) {
        return false;
    }

    uint64_t* confirms = (uint64_t*)sstate_prepare_service_msg(
        sstate, peer->addr, MDP_MSG_FLAG_SERVICE_CONFIRMATION, sizeof(uint64_t), tx_tag{ pkt_class::heartbeat, peer.get(), 0 });
    if (confirms == nullptr) {
        return false;
    }

    *confirms = peer->complete_confirmed_msg_id.load(std::memory_order_relaxed);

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
        sstate_prepare_peer_confirms(inst, peer);
    }
}

static void sender_generate_load(mdp::context::impl& inst)
{
    sender_state& sstate = inst.sstate;
    int64_t& number_of_load_messages = sstate.load_remaining;
    for (int count = 0; sstate.msg_count < sstate.messages_capacity && number_of_load_messages > 0 && count < 32;
         number_of_load_messages--, count++) {
        // TODO: Nobody waits for confirmation, because peer not created yet, because data msgs generated inside sender thread
        void* data = sstate_prepare_data_msg(
            sstate, *inst.cfg.load_target, sstate.payload_max_size, sstate.last_id++); // peer->last_sended_msg_id
        if (data) {
            memset(data, 0xAB, sstate.payload_max_size);
        } else {
            break;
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

    sstate.msg_sent = 0;
    // Send packets
    while (sstate.msg_sent < sstate.msg_count) {
        if (inst.stopping()) {
            return;
        }
        int r = sendmmsg(inst.sock.native_handle(), sstate.messages + sstate.msg_sent, sstate.msg_count - sstate.msg_sent, 0);
        if (r <= 0) {
            int err = errno;
            MDP_LOG(inst.log, mdp::log_level::debug, "sender", "sendmmsg(): r=%d, errno=%d (%s)", r, err, strerror(err));

            if (err == EAGAIN || err == EWOULDBLOCK || err == EINTR || err == ECONNREFUSED) {
                continue;
            }

            MDP_LOG(inst.log, mdp::log_level::error, "sender", "sendmmsg() failed, stopping the instance");
            inst.fail({ mdp::error_code::send_failed, err, "sendmmsg() failed: " + std::string(strerror(err)) });
            return;
        }
        add(inst.io_ctrs.sendmmsg_calls);
        add(inst.io_ctrs.sendmmsg_datagrams, r);
        MDP_TRACE_LOG(inst.log, "sender", "sendmmsg() sent %d of %d", r, sstate.msg_count - sstate.msg_sent);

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

    // Next - put generated payload into packets buffer
    if (inst.cfg.load_target) {
        sender_generate_load(inst);
    }

    sender_send_messages(inst);

    // std::this_thread::sleep_for(1s);
}

void sender_thread_loop(mdp::context::impl& inst)
{
    while (!inst.stopping()) {
        sender_thread_task(inst);
    }
}
