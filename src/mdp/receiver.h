#pragma once

// Receiver: packet reception and dispatch.

#include "config.h"
#include "mdp.h"
#include "stats.h"
#include "wire.h"

#include <netinet/in.h>
#include <sys/socket.h>

struct receiver_state
{
    mdp_endpoint_t listen_addr;

    stats_t stats;
    stats_t data_stats;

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

extern receiver_state rstate;

void receiver_thread_loop();
