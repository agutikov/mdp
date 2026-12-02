#pragma once

// Receiver: packet reception and dispatch.

#include "mdp/context.h"
#include "protocol.h"
#include "stat_counters.h"
#include "wire.h"

#include <netinet/in.h>
#include <sys/socket.h>

struct receiver_state
{
    // mmsghdr contains pointer to sockaddr_in and array of iovec
    // mdp_iovecs contains MDP message header buffer and payload buffer
    struct mmsghdr messages[MAX_MSG];
    struct sockaddr_in addrs[MAX_MSG];
    mdp_iovecs iovecs[MAX_MSG];
    mdp_msg_header headers[MAX_MSG];
    char buffers[MAX_MSG][MTU_SIZE];

    receiver_state()
    {
        int i;
        for (i = 0; i < MAX_MSG; i++) {
            struct mmsghdr* msg = &messages[i];

            msg->msg_hdr.msg_iov = &(iovecs[i].header_iovec);
            msg->msg_hdr.msg_iovlen = 2;
            msg->msg_hdr.msg_name = &addrs[i];
            msg->msg_hdr.msg_namelen = sizeof(addrs[i]);

            iovecs[i].payload_iovec.iov_base = buffers[i];
            iovecs[i].payload_iovec.iov_len = sizeof(buffers[i]);

            iovecs[i].header_iovec.iov_base = &headers[i];
            iovecs[i].header_iovec.iov_len = sizeof(headers[i]);
        }
    }

} __attribute__((aligned(64)));

struct rx_kind
{
    pkt_class cls;
    malformed_reason why;
};

// Class of a received datagram of `len` bytes whose header is `h` (the header
// is read only when len covers it).
rx_kind classify_rx(const mdp_msg_header* h, size_t len);

void receiver_thread_loop(mdp::context::impl& inst);
