#pragma once

// Synthetic traffic of the test programs (helper_peer, tests): everything the library is given goes through
// the public API (mdp/context.h); the library itself generates nothing.

#include "mdp/context.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

// Sends `count` messages of `size` bytes (every byte 0xAB) to `target`, as fast
// as the library accepts them, and discards the events of the sent messages.
// Returns the number of messages accepted; stops early when `stop` is set or
// the context is stopped.
inline int64_t generate_load(mdp::context& ctx, mdp::peer_id target, int64_t count, size_t size, const std::atomic<bool>& stop)
{
    mdp::buffer payload(size);
    std::fill(payload.span().begin(), payload.span().end(), std::byte{ 0xAB });
    std::vector<mdp::event> events;
    int64_t accepted = 0;
    while (accepted < count && !stop.load(std::memory_order_relaxed)) {
        mdp::sent_message r = ctx.send(target, payload.cspan());
        if (r.status == mdp::send_status::ok) {
            accepted++;
        } else if (r.status == mdp::send_status::queue_full) {
            std::this_thread::yield();
        } else {
            break;
        }
        if ((accepted & 1023) == 0 || r.status != mdp::send_status::ok) {
            events.clear();
            ctx.poll_events(events, 4096);
        }
    }
    return accepted;
}

// Takes received messages from the context until `stop` is set.
inline void drain_received(mdp::context& ctx, const std::atomic<bool>& stop)
{
    std::vector<mdp::received_message> batch;
    while (!stop.load(std::memory_order_relaxed)) {
        batch.clear();
        ctx.receive(batch, 1024, std::chrono::milliseconds(100));
    }
}
