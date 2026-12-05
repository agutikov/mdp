#pragma once

// Receiver: packet reception and dispatch.

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "stat_counters.h"
#include "wire.h"

#include <chrono>
#include <map>
#include <netinet/in.h>
#include <sys/socket.h>
#include <vector>

struct receiver_state
{
    // One contiguous slot per datagram: the whole datagram, header included.
    static constexpr int slots = 1024;          // datagram slots per recvmmsg() call
    static constexpr size_t max_held = 100'000; // datagrams a packet filter holds back at most

    // Datagrams a packet filter holds back, by release time.
    struct held_datagram
    {
        mdp::endpoint addr;
        mdp::buffer datagram;
    };
    std::multimap<std::chrono::steady_clock::time_point, held_datagram> held;

    std::vector<struct mmsghdr> messages;
    std::vector<struct sockaddr_in> addrs;
    std::vector<struct iovec> iovecs;
    mdp::buffer storage;
    size_t slot_size; // header + block_size: the same for data and confirmations; a larger datagram arrives truncated and is
                      // malformed

    explicit receiver_state(const mdp::config& cfg) :
        messages(slots), addrs(slots), iovecs(slots),
        storage(static_cast<size_t>(slots) * (mdp::datagram_header_size + cfg.block_size)),
        slot_size(mdp::datagram_header_size + cfg.block_size)
    {
        for (int i = 0; i < slots; i++) {
            messages[i] = {};
            iovecs[i].iov_base = slot(i).data();
            iovecs[i].iov_len = slot_size;
            messages[i].msg_hdr.msg_iov = &iovecs[i];
            messages[i].msg_hdr.msg_iovlen = 1;
            messages[i].msg_hdr.msg_name = &addrs[i];
            messages[i].msg_hdr.msg_namelen = sizeof(addrs[i]);
        }
    }

    std::span<std::byte> slot(int i) { return storage.span().subspan(static_cast<size_t>(i) * slot_size, slot_size); }
};

// Validates, counts and dispatches one received datagram.
void handle_datagram(mdp::context::impl& inst, const mdp::endpoint& addr, std::span<const std::byte> datagram, bool truncated);

void receiver_thread_loop(mdp::context::impl& inst);
