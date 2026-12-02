#pragma once

// Sender: packet preparation, sendmmsg loop, load generator.

#include "mdp/context.h"
#include "protocol.h"
#include "stat_counters.h"
#include "wire.h"

#include <cstdint>
#include <cstdlib>
#include <sys/socket.h>
#include <vector>

struct mdp_peer;

// Class, owning peer (null for generated load) and the number of
// retransmitted confirmation entries of a prepared datagram.
struct tx_tag
{
    pkt_class cls = pkt_class::data;
    mdp_peer* peer = nullptr;
    uint32_t retransmitted_entries = 0;
};

struct sender_state
{
    int64_t last_id = 1;

    bool confirmations_overflow = false;

    int64_t load_remaining = 0; // data messages the generator may still produce

    int messages_capacity = 1024;
    int msg_count = 0;
    int msg_sent = 0;
    struct mmsghdr* messages; // TODO: add endpoints where mmsghtd::msg_hdr::msg_name will point

    int payload_max_size = 1024;
    char* payloads = nullptr;

    mdp_iovecs* iovecs;
    mdp_msg_header* headers;

    // What each prepared datagram is, for the counters when it is sent.
    std::vector<tx_tag> tags;

    int msg_confirms_capacity;

    sender_state(const sender_state&) = delete;
    sender_state& operator=(const sender_state&) = delete;

    ~sender_state()
    {
        free(messages);
        free(iovecs);
        free(headers);
        free(payloads);
    }

    sender_state()
    {
        msg_confirms_capacity = payload_max_size / sizeof(uint64_t) - 1;

        messages = (mmsghdr*)calloc(messages_capacity, sizeof(struct mmsghdr));
        iovecs = (mdp_iovecs*)calloc(messages_capacity, sizeof(struct mdp_iovecs));
        headers = (mdp_msg_header*)calloc(messages_capacity, sizeof(struct mdp_msg_header));
        payloads = (char*)malloc(messages_capacity * payload_max_size);
        tags.resize(messages_capacity);

        for (int i = 0; i < messages_capacity; i++) {
            struct mdp_iovecs* iovec = &iovecs[i];
            struct mmsghdr* msg = &messages[i];

            msg->msg_hdr.msg_iov = &iovec->header_iovec;
            msg->msg_hdr.msg_iovlen = 2;

            iovec->payload_iovec.iov_base = (void*)(payloads + i * payload_max_size);
            iovec->payload_iovec.iov_len = 0;

            iovec->header_iovec.iov_base = (void*)&headers[i];
            iovec->header_iovec.iov_len = sizeof(headers[i]);
            headers[i].crc32 = 0;
            headers[i].multipart_msg_block_seq_num = 0;
            headers[i].msg_size_bytes = 0;
            headers[i].flags_and_id = 0;
        }
    }
};

void sender_thread_loop(mdp::context::impl& inst);
