#pragma once

// The state of one instance: everything the receiver and sender threads touch.

#include "mdp/context.h"

#include "logger.h"
#include "peer.h"
#include "receiver.h"
#include "sender.h"
#include "stat_counters.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace mdp {

struct context::impl
{
    config cfg;

    // Used for the socket handle only (address resolution is mdp::resolve()).
    asio::io_context io;
    asio::ip::udp::socket sock;

    logger log;
    atomic_counters ctrs;       // the whole instance
    atomic_io_counters io_ctrs; // socket calls

    receiver_state rstate;
    sender_state sstate;
    peer_table peers;

    std::atomic<bool> stop_flag{ false };

    std::mutex lifecycle_mutex; // start()/stop()
    bool started = false;
    bool stopped = false;
    std::thread receiver_thread;
    std::thread sender_thread;

    mutable std::mutex error_mutex;
    std::optional<error> first_error;

    explicit impl(config c);

    bool stopping() const { return stop_flag.load(std::memory_order_acquire); }

    // Unblocks the receiver thread and makes both loops exit.
    void request_stop();

    // Records the first error, stops both threads, calls config::on_error.
    void fail(error e);
};

} // namespace mdp
