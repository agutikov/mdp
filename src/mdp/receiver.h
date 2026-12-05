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

namespace mdp {

struct receiver_state
{
    static constexpr size_t max_held = 100'000; // datagrams a packet filter holds back at most

    // Datagrams a packet filter holds back, by release time.
    struct held_datagram
    {
        endpoint addr;
        buffer datagram;
    };
    std::multimap<std::chrono::steady_clock::time_point, held_datagram> held;

    // One contiguous slot per datagram: the whole datagram, header included. As many as config::receive_slots,
    // the most one recvmmsg() call takes.
    const size_t slots;
    std::vector<struct mmsghdr> messages;
    std::vector<struct sockaddr_in> addrs;
    std::vector<struct iovec> iovecs;
    buffer storage;
    size_t slot_size; // header + block_size: the same for data and confirmations; a larger datagram arrives truncated and is
                      // malformed

    explicit receiver_state(const config& cfg) :
        slots(cfg.receive_slots), messages(slots), addrs(slots), iovecs(slots),
        storage(slots * (datagram_header_size + cfg.block_size)), slot_size(datagram_header_size + cfg.block_size)
    {
        for (size_t i = 0; i < slots; i++) {
            messages[i] = {};
            iovecs[i].iov_base = slot(i).data();
            iovecs[i].iov_len = slot_size;
            messages[i].msg_hdr.msg_iov = &iovecs[i];
            messages[i].msg_hdr.msg_iovlen = 1;
            messages[i].msg_hdr.msg_name = &addrs[i];
            messages[i].msg_hdr.msg_namelen = sizeof(addrs[i]);
        }
    }

    // The headers of `messages` point into the other members: neither copied nor moved.
    receiver_state(const receiver_state&) = delete;
    receiver_state& operator=(const receiver_state&) = delete;
    receiver_state(receiver_state&&) = delete;
    receiver_state& operator=(receiver_state&&) = delete;
    ~receiver_state() = default;

    std::span<std::byte> slot(size_t i) { return storage.span().subspan(i * slot_size, slot_size); }
};

// Validates, counts and dispatches one received datagram.
void handle_datagram(context::impl& inst, const endpoint& addr, std::span<const std::byte> datagram, bool truncated);

void receiver_thread_loop(context::impl& inst);

} // namespace mdp
