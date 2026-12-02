#include "receiver.h"

#include "instance.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

void peer_copy_rcvd_data(std::shared_ptr<mdp_peer> peer, void* ptr, uint32_t size)
{
    std::vector<uint8_t> v(size);
    memcpy(v.data(), ptr, v.size());

    // peer->rcvd.push_back(std::move(v));

    if (peer->rcvd.size() >= 1000000) {
        peer->rcvd.clear();
    }
}

void handle_data_msg(mdp::context::impl& inst,
                     const mdp_msg_header* mdp_msg,
                     const mdp::endpoint& peer_addr,
                     const iovec* payload_iovec)
{
    // printf("%s\n", addr_to_str(&peer_addr));

    auto peer = inst.peers.get_or_create_peer(peer_addr);

    peer_copy_rcvd_data(peer, payload_iovec->iov_base, mdp_msg->msg_size_bytes);

    peer->push_confirmation(mdp_msg->flags_and_id);

    inst.rstate.data_stats.consume(1, mdp_msg->msg_size_bytes);
}

void peer_consume_confirmations(std::shared_ptr<mdp_peer> peer, const uint64_t* confirms, int conf_number)
{
    for (int i = 0; i < conf_number; i++) {
        // printf("peer_consume_confirmations(): %d %d %lu %lu\n", conf_number, i, confirm_msg_id,
        // peer->complete_confirmed_msg_id);

        if ((confirms[i] & MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED)) == MDP_MSG_FLAGS(MDP_MSG_FLAG_DELIVERED)) {

            uint64_t confirm_msg_id = MDP_GET_ID(confirms[i]);
            // TODO: confirm message delivery (delete transmission)

            // update complete_confirmed_msg_id
            // TODO: stub implementation - correct is getting min id of pending data messages (no pending data messages
            // implemented)
            if (peer->complete_confirmed_msg_id < confirm_msg_id) {
                peer->complete_confirmed_msg_id = confirm_msg_id;
            }
        }
    }
}

void handle_confirm_msg(mdp::context::impl& inst,
                        const mdp_msg_header* mdp_msg,
                        const mdp::endpoint& peer_addr,
                        const iovec* payload_iovec)
{
    uint64_t* confirms = (uint64_t*)payload_iovec->iov_base;
    int conf_number = mdp_msg->msg_size_bytes / sizeof(uint64_t) - 1;
    // printf("%d %d\n", mdp_msg->msg_size_bytes, conf_number);

    auto peer = inst.peers.get_or_create_peer(peer_addr);

    // printf("handle_confirm_msg(): %d\n", conf_number);

    if (conf_number > 0) {
        // Producer side (data message sender)
        peer_consume_confirmations(peer, confirms + 1, conf_number);
    }
    // Consumer side (data message receiver)
    peer->peers_complete_confirmed_msg_id = *confirms;
}

void handle_service_msg(mdp::context::impl& inst,
                        const mdp_msg_header* mdp_msg,
                        const mdp::endpoint& peer_addr,
                        const iovec* payload_iovec)
{
    if ((mdp_msg->get_flags() & MDP_MSG_FLAG_SERVICE_CONFIRMATION) == MDP_MSG_FLAG_SERVICE_CONFIRMATION) {
        handle_confirm_msg(inst, mdp_msg, peer_addr, payload_iovec);
    }
}

mdp::endpoint from_msghdr(const msghdr* hdr)
{
    mdp::endpoint ep;
    ep.resize(hdr->msg_namelen);
    memcpy(ep.data(), hdr->msg_name, ep.size());

    // printf("msghdr(size=%d) -> endpoint(%s)\n", hdr->msg_namelen, to_string(ep).c_str());

    return ep;
}

void handle_rcvd_msg(mdp::context::impl& inst, const mmsghdr* msg, size_t /*length*/)
{
    // printf(">> %p %d %p %d\n", msg->msg_hdr.msg_name, msg->msg_hdr.msg_namelen, msg->msg_hdr.msg_control,
    // msg->msg_hdr.msg_controllen);

    mdp::endpoint peer_addr = from_msghdr(&msg->msg_hdr);

    const mdp_msg_header* mdp_msg = (const mdp_msg_header*)msg->msg_hdr.msg_iov->iov_base;
    // printf("%s: %d 0x%02X %llu %d\n", addr_to_str(&peer_addr), msg->msg_len, mdp_msg->get_flags(), mdp_msg->get_id(),
    // mdp_msg->msg_size_bytes);

    iovec* payload_iovec = &msg->msg_hdr.msg_iov[1];

    // printf("handle_rcvd_msg 0x%02X 0x%016lX\n", mdp_msg->get_flags(), mdp_msg->flags_and_id);

    if ((mdp_msg->get_flags() & MDP_MSG_FLAG_SERVICE) == 0) {
        handle_data_msg(inst, mdp_msg, peer_addr, payload_iovec);
    } else {
        handle_service_msg(inst, mdp_msg, peer_addr, payload_iovec);
    }
}

static void handle_rcvd_msgs(mdp::context::impl& inst, int rcvd_count)
{
    int i, bytes = 0;
    for (i = 0; i < rcvd_count; i++) {
        struct mmsghdr* msg = &inst.rstate.messages[i];
        /* char *buf = msg->msg_hdr.msg_iov->iov_base; */
        int len = msg->msg_len;

        handle_rcvd_msg(inst, msg, msg->msg_len);

        msg->msg_hdr.msg_flags = 0;
        msg->msg_len = 0;
        bytes += len;
    }
    inst.rstate.stats.consume(rcvd_count, bytes);
}

static void receiver_thread_task(mdp::context::impl& inst)
{
    /* Blocking recv. */
    int r = recvmmsg(inst.sock.native_handle(), &inst.rstate.messages[0], MAX_MSG, MSG_WAITFORONE, NULL);
    // printf("recvmmsg %d\n", r);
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
        fprintf(stderr, "FATAL: recvmmsg()");
        inst.fail({ mdp::error_code::receive_failed, err, "recvmmsg() failed: " + std::string(strerror(err)) });
        return;
    }

    handle_rcvd_msgs(inst, r);
}

void receiver_thread_loop(mdp::context::impl& inst)
{
    while (!inst.stopping()) {
        receiver_thread_task(inst);
    }
}
