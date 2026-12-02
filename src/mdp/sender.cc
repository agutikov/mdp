#include "sender.h"

#include "net.h"
#include "peer.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <thread>

char _payload[1024] = "0123456789_0123456789_0123456789";

sender_state sstate;

void* sstate_prepare_msg(const mdp_endpoint_t& addr, uint32_t size, uint64_t flags_and_id)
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

    sstate.msg_count++;

    return iov->payload_iovec.iov_base;
}

void* sstate_prepare_data_msg(const mdp_endpoint_t& addr, uint32_t size, int64_t msg_id)
{
    // TODO: msg_id >>>>> peer->last_sended_msg_id
    return sstate_prepare_msg(addr, size, msg_id);
}

void* sstate_prepare_service_msg(const mdp_endpoint_t& addr, uint8_t flags, uint32_t size)
{
    return sstate_prepare_msg(addr, size, MDP_MSG_FLAGS(MDP_MSG_FLAG_SERVICE | flags));
}

// Do not check if will fit messages, expect caller will not try to send more than allowed
void sstate_prepare_confirmations(const mdp_endpoint_t& addr,
                                  uint64_t complete_confirmed_msg_id,
                                  const std::vector<uint64_t>& confirmations)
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

        uint64_t* confirms = (uint64_t*)sstate_prepare_service_msg(addr, MDP_MSG_FLAG_SERVICE_CONFIRMATION, size);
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

bool sstate_prepare_peer_first_confirm_msgs(std::shared_ptr<mdp_peer> peer)
{
    std::vector<uint64_t> confirmations_to_send = peer->get_first_confirmations_portion();

    if (!confirmations_to_send.empty()) {
        sstate_prepare_confirmations(peer->addr, peer->complete_confirmed_msg_id, confirmations_to_send);

        peer->add_pending_confirmations(confirmations_to_send);

        return true;
    }

    return false;
}

bool sstate_prepare_peer_confirm_msgs(std::shared_ptr<mdp_peer> peer)
{
    std::vector<uint64_t> confirmations_to_send = peer->get_confirmations_to_send();

    if (!confirmations_to_send.empty()) {
        sstate_prepare_confirmations(peer->addr, peer->complete_confirmed_msg_id, confirmations_to_send);

        return true;
    }

    return false;
}

bool sstate_prepare_peer_heartbeat_msg(std::shared_ptr<mdp_peer> peer)
{
    if (peer->last_heartbeat_sent + heartbeat_period > std::chrono::steady_clock::now()) {
        return false;
    }

    uint64_t* confirms = (uint64_t*)sstate_prepare_service_msg(peer->addr, MDP_MSG_FLAG_SERVICE_CONFIRMATION, sizeof(uint64_t));
    if (confirms == nullptr) {
        return false;
    }

    *confirms = peer->complete_confirmed_msg_id;

    return true;
}

void sstate_prepare_peer_confirms(std::shared_ptr<mdp_peer> peer)
{
    peer->trim_confirmations();

    if (sstate_prepare_peer_first_confirm_msgs(peer) || sstate_prepare_peer_confirm_msgs(peer) ||
        sstate_prepare_peer_heartbeat_msg(peer)) {
        peer->last_heartbeat_sent = std::chrono::steady_clock::now();
    }
}

static void sender_prepare_service_messages()
{
    auto all_peers = get_all_peers();

    for (auto peer : all_peers) {
        sstate_prepare_peer_confirms(peer);
    }
}

int64_t number_of_load_messages = 1000'000'000;

static void sender_generate_load()
{
    for (int count = 0; sstate.msg_count < sstate.messages_capacity && number_of_load_messages > 0 && count < 32;
         number_of_load_messages--, count++) {
        // TODO: Nobody waits for confirmation, because peer not created yet, because data msgs generated inside sender thread
        void* data =
            sstate_prepare_data_msg(sstate.target_addr, sstate.payload_max_size, sstate.last_id++); // peer->last_sended_msg_id
        if (data) {
            memset(data, 0xAB, sstate.payload_max_size);
        } else {
            break;
        }
    }
}

static void sender_send_messages()
{
    if (sstate.msg_count == 0) {
        std::this_thread::sleep_for(1ms); // TODO: Look for a better way :)
        return;
    }

    sstate.msg_sent = 0;
    // Send packets
    while (sstate.msg_sent < sstate.msg_count) {

        // printf("sendmmsg(): msg_count=%d, msg_sent=%d\n", sstate.msg_count, sstate.msg_sent);

        int r = sendmmsg(sock.native_handle(), sstate.messages + sstate.msg_sent, sstate.msg_count - sstate.msg_sent, 0);
        if (r <= 0) {
            fprintf(stderr, "sendmmsg(): r=%d, errno=%d\n", r, errno);

            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                printf("sendmmsg():  EAGAIN,EWOULDBLOCK,EINTR\n");
                continue;
            }

            if (errno == ECONNREFUSED) {
                printf("sendmmsg(): ECONNREFUSED\n");
                continue;
            }

            fprintf(stderr, "exit(EXIT_FAILURE)\n");
            exit(EXIT_FAILURE);
        }

        // Count sent bytes and messages
        int i, bytes = 0;
        for (i = sstate.msg_sent; i < sstate.msg_sent + r; i++) {
            struct mmsghdr* msg = &sstate.messages[i];
            /* char *buf = msg->msg_hdr.msg_iov->iov_base; */
            bytes += msg->msg_len;
            msg->msg_hdr.msg_flags = 0;
            msg->msg_len = 0;
        }
        sstate.stats.consume(r, bytes);

        sstate.msg_sent += r;
    }
}

static void sender_thread_task()
{
    sstate.msg_count = 0;

    // First - put confirmations into packets buffer
    sender_prepare_service_messages();

    // Next - put generated payload into packets buffer
    if (sstate.gen_load) {
        sender_generate_load();
    }

    sender_send_messages();

    // std::this_thread::sleep_for(1s);
}

void sender_thread_loop()
{
    while (1) {
        sender_thread_task();
    }
}
