#pragma once

// The state of one instance: what its engine thread and the calls of the application touch.

#include "mdp/context.h"

#include "engine.h"
#include "instance_memory.h"
#include "memory_plan.h"
#include "payload_memory.h"
#include "peer.h"
#include "queue.h"
#include "receiver.h"
#include "sender.h"
#include "stat_counters.h"
#include "timing.h"
#include "wake.h"

#include <spdlog/spdlog.h>

#include <atomic>
#include <condition_variable>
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
    // The record stays in the table while an entry of it is in the queue (mdp_peer::delivery_queue_length).
    mdp_peer* peer = nullptr;
    msg_id id = 0;
    std::byte* data = nullptr;   // a message of one datagram, in its delivery block (payload_memory.h)
    std::byte* chunk = nullptr;  // of that block
    std::byte** table = nullptr; // a message of several blocks: its blocks, in index order, in the reassembly pool
    uint32_t blocks = 0;         // the length of the table
    uint32_t size = 0;           // payload bytes of the message
    bool done = false;           // handed to the application and let go of: popped once everything before it is
    std::chrono::steady_clock::time_point entered; // when it entered the queue; set only when the timing is on
};

struct context::impl
{
    config cfg;

    // What the memory limit makes of the keys (memory_plan.h), and the memory made of it: the region, every page written.
    // Before everything that is made of it.
    const memory_plan plan;
    instance_memory mem;
    slot_pool slots;
    peer_environment env;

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

    // The engine's: the lock of its state, how it sleeps, and what it receives into and sends from.
    engine_lock engine;
    engine_wake wake;
    receiver_state rstate;
    sender_state sstate;
    std::shared_ptr<reassembly_budget> budget; // memory of the messages being reassembled, all peers
    peer_table peers;

    // Messages waiting for receive(), and events waiting for poll_events(). The producer of each is whoever holds the
    // engine lock; the consumers hold the mutex of `rx` or `ev`.
    spsc_ring<rx_entry> delivery;
    delivery_blocks blocks_of_delivery; // where the messages of one datagram in the queue are
    sleepers rx;
    std::condition_variable rx_drained_cv; // everything queued was handed out (stop waits for the application)
    bool receiver_open = false;            // a batch_receiver is open (under rx.mutex)
    // The length of the delivery queue above which the confirmations of received messages are held back
    // (config::confirmation_hold_percent).
    const size_t hold_above;
    bool rx_full_warned = false;
    spsc_ring<event> events;
    sleepers ev;
    bool events_overflow_warned = false;

    std::atomic<bool> stop_flag{ false };
    // stop(timeout) is running its sequence: send() refuses new messages, new peers and new message ids
    // are refused (see "Stopping" in mdp/context.h).
    std::atomic<bool> closing{ false };
    // The memory section of the statistics: read between two pieces of the engine's work.
    memory_stats memory_snapshot() const;

    std::atomic<bool> peer_limit_logged{ false };
    std::atomic<bool> closing_peer_logged{ false };

    std::mutex lifecycle_mutex; // start()/stop()
    bool started = false;
    bool stopped = false;
    std::thread engine_thread;

    mutable std::mutex error_mutex;
    std::optional<error> first_error;

    explicit impl(config c);

    bool stopping() const { return stop_flag.load(std::memory_order_acquire); }

    // Appends to the events queue (dropping the oldest beyond the limit).
    void push_event(event_type type, peer_id peer, msg_id id);

    // Wakes the application threads that sleep in receive(), take() or poll_events() and have something to take.
    void wake_consumers()
    {
        if (delivery.unpassed() != 0) {
            rx.notify();
        }
        if (!events.empty()) {
            ev.notify();
        }
    }

    // Queues a received message for receive(): one of one datagram, which is placed into a delivery block, or a
    // reassembled one, whose blocks are taken. False (and the table is not taken) when the delivery queue is full.
    bool deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, std::span<const std::byte> payload);
    bool deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, receiver_window::block_table& table);

    // The consumers': the blocks of a message of several blocks go back to the pool of reassembly (receive() and release()
    // have no more use of them), under the lock of the delivery queue.
    void give_back(rx_entry& entry);

    // The bytes receive() and linearize() copied out (statistics `copies`; the others are in `env` and the peers).
    std::atomic<uint64_t> copied_out{ 0 };
    std::atomic<uint64_t> copied_linearized{ 0 };

private:
    // Whether the delivery queue takes one more message of `bytes`; the first refusal is logged.
    bool delivery_has_room(size_t bytes);
    void queue_delivery(mdp_peer& peer, rx_entry entry);

public:
    // True while the application is so far behind that no received message is confirmed. A closing instance confirms
    // what it has accepted.
    bool holds_confirmations() const { return delivery.size() > hold_above && !closing.load(std::memory_order_acquire); }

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
    bool quiescent();

    // True when a closing notice to every peer (a blacklisted one is sent nothing) has left.
    bool peers_told();

    // Starts closing: new peers and new ids are refused, every peer is told.
    void begin_closing();

    // What receive() and take() do with the entry at the read position: counts it as handed over and records its timing
    // (`now`, the consumer's reading of the clock when the timing is on, is taken again for an entry later than it). The
    // consumers' lock is held.
    void hand_out(const rx_entry& entry, uint64_t size, time_point& now);

    // The records of the entries popped learn of them one run of a peer at a time (mdp_peer::delivery_out): a record may
    // go from then on.
    struct peer_run
    {
        mdp_peer* peer = nullptr;
        uint64_t entries = 0;
        void end();
    };
    // Pops the entries at the front of the delivery queue that are done with and returns how many; `last` is ended by
    // the caller. The consumers' lock is held.
    size_t pop_done(peer_run& last);
    // After a consumer popped `popped` entries: lets the confirmations held back go when the queue is short again.
    void popped_down(size_t popped) const;

    // Drops what was never handed out; returns how many messages.
    uint64_t drop_unread();

    // Seals the send queues, wakes whoever sleeps and makes the engine's loop exit.
    void request_stop();

    // Records the first error, stops the engine, calls config::on_error.
    void fail(error e);
};

} // namespace mdp
