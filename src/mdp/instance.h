#pragma once

// The state of one instance: everything the receiver and sender threads touch.

#include "mdp/context.h"

#include "peer.h"
#include "receiver.h"
#include "sender.h"
#include "stat_counters.h"
#include "timing.h"

#include <spdlog/spdlog.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unistd.h>

namespace mdp {

// The incarnation of a run that starts now: the time and the process id.
inline uint64_t mint_incarnation()
{
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
    return wire::make_incarnation(static_cast<uint64_t>(ms.count()), static_cast<uint64_t>(::getpid()));
}

// A message waiting for receive().
struct rx_entry
{
    std::shared_ptr<mdp_peer> peer;
    msg_id id = 0;
    mdp::buffer payload;
    std::chrono::steady_clock::time_point entered; // when it entered the queue; set only when the timing is on
};

struct context::impl
{
    config cfg;

    // The incarnation of this run of the instance (see wire.h), made when it was created.
    const uint64_t incarnation;

    // Used for the socket handle only (address resolution is mdp::resolve()).
    asio::io_context io;
    asio::ip::udp::socket sock;
    // The local address (kept: the socket is closed by stop()).
    endpoint local;

    std::shared_ptr<spdlog::logger> log; // named by the local endpoint, not registered with spdlog
    atomic_counters ctrs;                // the whole instance
    atomic_io_counters io_ctrs;          // socket calls
    mdp::socket_sizes socket_sizes;      // what the kernel gave the socket (set before start, then read only)

    // Timing (config::latency_histograms, config::message_trace_capacity): null when off. Set in the
    // constructor, never changed. A received message is stamped when it enters the queue only if
    // one of them exists.
    std::unique_ptr<latency_set> latency; // the instance, every peer evicted or not
    std::unique_ptr<trace_ring> trace;
    bool stamp_received = false;

    // Recovery (config::recovery_histograms): null when off; the instance's distributions, every peer
    // evicted or not. Declared before the peers, which report to it.
    std::unique_ptr<recovery_set> recovery;

    receiver_state rstate;
    sender_state sstate;
    std::shared_ptr<reassembly_budget> budget; // memory of the messages being reassembled, all peers
    peer_table peers;

    // Messages waiting for receive(), and events waiting for poll_events().
    std::mutex rx_mutex;
    std::condition_variable rx_cv;
    std::condition_variable rx_drained_cv; // the delivery queue became empty (stop waits for the application)
    std::deque<rx_entry> rx_queue;
    // The length of rx_queue, for the send thread to read without rx_mutex, and the length above which the confirmations
    // of received messages are held back (config::confirmation_hold_percent).
    std::atomic<size_t> rx_waiting{ 0 };
    const size_t hold_above;
    bool rx_full_warned = false; // under rx_mutex
    std::mutex event_mutex;
    std::condition_variable event_cv;
    std::deque<event> events;
    bool events_overflow_warned = false;

    std::atomic<bool> stop_flag{ false };
    // stop(timeout) is running its sequence: send() refuses new messages, new peers and new message ids
    // are refused (see "Stopping" in mdp/context.h).
    std::atomic<bool> closing{ false };
    std::atomic<bool> closing_peer_logged{ false };

    std::mutex lifecycle_mutex; // start()/stop()
    bool started = false;
    bool stopped = false;
    std::thread receiver_thread;
    std::thread sender_thread;

    mutable std::mutex error_mutex;
    std::optional<error> first_error;

    explicit impl(config c);

    bool stopping() const { return stop_flag.load(std::memory_order_acquire); }

    // Appends to the events queue (dropping the oldest beyond the limit).
    void push_event(event_type type, peer_id peer, msg_id id);

    // Queues a received message for receive(). False (and `payload` is not
    // moved from) when the delivery queue is full.
    bool deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, buffer&& payload);

    // True while the application is so far behind that no received message is confirmed. A closing instance confirms
    // what it has accepted.
    bool holds_confirmations() const
    {
        return rx_waiting.load(std::memory_order_relaxed) > hold_above && !closing.load(std::memory_order_acquire);
    }

    // Counts and publishes what the sender window reported for `peer`; `now` is the time the events
    // were handled (the stamp of the confirmation).
    void publish_events(mdp_peer& peer, std::span<const sender_window::event> ended, time_point now);

    // Records the timing of a message of `peer` that reached its outcome (when the timing is on).
    void time_outcome(mdp_peer& peer, const sender_window::event& e, record_kind kind, time_point now);

    // The MTU toward `remote`, or of the bound interface when it is empty: config::mtu_source when
    // set, else the system's answer. Nothing when it is not known.
    std::optional<size_t> lookup_mtu(const std::optional<endpoint>& remote) const;

    // Counts and logs a peer refused for data because the largest datagram does not fit its path
    // (`mtu` bytes). `how` says where it was found.
    void note_peer_refused(mdp_peer& peer, size_t mtu, const char* how);
    void count_peer_refused(mdp_peer& peer);
    void log_peer_refused(const mdp_peer& peer, size_t mtu, const char* how);

    // Looks up the route to a record that is being made for a datagram from an unknown address, before the table shows
    // it, and refuses it for data when the largest datagram does not fit. Returns the MTU of a refusal, which the caller
    // logs once the record is in the table.
    std::optional<size_t> check_new_peer(mdp_peer& peer);

    // Counts (and warns about) sender window misuse detected for `peer`.
    void note_anomalies(mdp_peer& peer);

    // True when nothing is waiting to be sent or confirmed (see "Stopping" in context.h). With `closing` the
    // peers' watermarks must also have passed everything confirmed or refused to them.
    bool quiescent() const;

    // Starts closing: new peers and new ids are refused, every peer is told.
    void begin_closing();

    // Drops what is left in the delivery queue; returns how many messages.
    uint64_t drop_unread();

    // Unblocks the receiver thread and makes both loops exit.
    void request_stop();

    // Records the first error, stops both threads, calls config::on_error.
    void fail(error e);
};

} // namespace mdp
