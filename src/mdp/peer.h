#pragma once

// Peers: per-peer state and the peer table.
//
// Locking: `mtx` protects everything below it that is not atomic. Lock order:
// peer mtx, then the instance's rx_mutex or event_mutex; never the reverse.

#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "protocol.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "timing.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

struct mdp_peer : std::enable_shared_from_this<mdp_peer>
{
    using payload_ptr = std::shared_ptr<const mdp::buffer>;

    mdp_peer(mdp::peer_id id,
             const mdp::endpoint& addr,
             const mdp::config& cfg,
             std::shared_ptr<mdp::reassembly_budget> budget,
             uint64_t incarnation,
             mdp::recovery_set* instance_recovery);

    const mdp::peer_id id;
    const mdp::endpoint addr;

    // Pinned by connect(); blacklisted by blacklist(); time (steady clock,
    // nanoseconds since its epoch) of the last datagram from the peer, 0 = none.
    std::atomic<bool> pinned{ false };
    std::atomic<bool> blacklisted{ false };
    std::atomic<int64_t> last_rx_ns{ 0 };
    const int64_t created_ns;
    std::atomic<bool> id_exhausted{ false };

    // The MTU of the route to the peer when it was last looked up (0: not known), and whether the
    // largest datagram does not fit it: then nothing is sent to the peer and send() refuses.
    std::atomic<uint64_t> path_mtu{ 0 };
    std::atomic<bool> mtu_refused{ false };

    // Counters of the datagrams attributed to this peer.
    atomic_counters ctrs;

    // The latency histograms of this peer; null when config::latency_histograms is off.
    const std::unique_ptr<mdp::latency_set> latency;

    // The recovery distributions of this peer; null when config::recovery_histograms is off.
    const std::unique_ptr<mdp::recovery_set> recovery;
    mdp::recovery_set* const instance_recovery; // the instance's, same condition
    std::unique_ptr<mdp::recovery_tap> tap;     // what the sender window reports to

    // Received messages of this peer in the instance's delivery queue (changed
    // under the instance's rx_mutex).
    std::atomic<uint64_t> delivery_queue_length{ 0 };

    std::mutex mtx;
    bool evicted = false; // set under mtx by eviction; the peer is then out of the table

    // ---- sending ---------------------------------------------------------

    struct queued_message
    {
        mdp::msg_id id;
        payload_ptr payload;
        mdp::time_point queued_at;
    };
    uint64_t last_id = 0; // last id given by enqueue(); tests may set it
    std::deque<queued_message> out_queue;
    // Message ids are consecutive from 1: `tracked[i]` is the state of id `tracked_base + i`.
    std::deque<mdp::message_status> tracked;
    uint64_t tracked_base = 1;
    mdp::sender_window swin;
    std::deque<mdp::sender_window::transmission> backlog; // retransmissions waiting for a datagram slot
    uint64_t anomalies_reported = 0;

    enum class enqueue_result
    {
        ok,
        full,      // queued + unconfirmed messages reached the limit
        exhausted, // ids passed 2^53
        evicted,   // the record left the table: nothing would ever send what it queued
    };
    // Queues a message and gives it the next id.
    enqueue_result enqueue(payload_ptr payload, size_t max_messages, size_t max_tracked, mdp::msg_id& id_out);

    struct tx_item
    {
        mdp::msg_id id;
        payload_ptr payload;
        bool retransmission;
        bool multipart = false; // one block of the message, not the whole message
        uint32_t block = 0;
    };
    // What to transmit now (at most `room` datagrams): retransmissions that are
    // due, then blocks of larger messages already started and queued messages
    // (in order) while the span last sent - watermark is below `max_span`.
    // Events (timeouts) go to `events`.
    void collect_tx(mdp::time_point now,
                    size_t room,
                    size_t max_span,
                    std::vector<tx_item>& items,
                    std::vector<mdp::sender_window::event>& events);

    // The peer is closing (its closing notice arrived, under mtx): messages queued for it end refused
    // without being sent, and its watermark is announced at every advance. Cleared when the peer restarts.
    bool closing = false;
    uint64_t announced_watermark = 0; // the watermark of the last service datagram prepared for the peer (sender thread only)
    std::chrono::steady_clock::time_point last_notice_sent{}; // our last closing notice to the peer (sender thread only)

    // The entries of a confirmation from the peer; events to publish are returned.
    mdp::sender_window::actions on_entries(std::span<const uint64_t> entries, mdp::time_point now);

    // A blocks entry (progress of a message sent as blocks).
    // Blocks of our message `id` that is pending as blocks (0: none): the bitmap size of its entry.
    uint64_t block_count(mdp::msg_id id);
    mdp::sender_window::actions on_block_entry(const mdp::wire::entry_view& e, mdp::time_point now);

    // Watermark to announce to the peer.
    uint64_t announce_watermark();

    mdp::message_status state_of(mdp::msg_id id);
    std::vector<mdp::message_info> states();

    // Window anomalies detected since the last call.
    uint64_t take_anomalies();

    // ---- receiving ---------------------------------------------------------

    mdp::receiver_window rwin;
    uint64_t max_id_seen = 0;
    // Stale data from this peer, for the rate-limited warning (under mtx).
    uint64_t stale_seen = 0;
    uint64_t stale_warn_at = 1;

    // ---- incarnations (under mtx) ----------------------------------------------
    //
    // A run of this instance and a run of the peer each have an incarnation (see
    // wire.h). `my_inc` is what we announce to this peer, `peer_inc` the run of the
    // peer we know (0: none yet). We send data only when `established`: the peer
    // answered our incarnation, so its state is that of our run. A greater
    // incarnation from the peer is a new run of it: its old state is dropped here
    // (restart_run), the record, its id and its counters stay.
    // Messages wait in out_queue until the peer has answered; one that waits as long as a
    // message would take to run out of retransmissions ends as a timeout (never sent).
    const std::chrono::steady_clock::duration hold_limit;
    uint64_t my_inc;
    uint64_t peer_inc = 0;
    bool established = false;
    uint64_t generation = 0; // runs of the peer seen; a message queued for the application belongs to one
    // A confirmation (hello, heartbeat) is due now: the peer does not know our incarnation yet, or we
    // just learned its own (set by the receiver thread, read by the sender thread).
    std::atomic<bool> hello_due{ true };
    uint64_t stale_inc_seen = 0; // for the rate-limited warning
    uint64_t stale_inc_warn_at = 1;

    struct observation
    {
        bool restarted = false; // a greater incarnation: the old state was dropped (see `ended`)
        bool stale = false;     // from an older run of the peer: nothing of the datagram counts
        bool answered = false;  // answers our run: its watermark and entries count
        bool foreign = false;   // answers another run of ours (not 0): nothing counts
        uint64_t old_inc = 0;   // the peer's incarnation before this datagram
    };
    // Applies the incarnation word (`author`) and the run answered (`answers`) of a
    // received confirmation (the caller holds mtx). Events (messages ended by a
    // restart) are appended.
    observation observe(uint64_t author, uint64_t answers, std::vector<mdp::sender_window::event>& events);

    // A closing notice from the peer (`o` is what observe() said about it): the peer is marked closing, and
    // when the notice answers this run the pending messages it names end as refused. Events are returned.
    mdp::sender_window::actions on_closing_notice(const observation& o,
                                                  std::span<const uint64_t> ids,
                                                  mdp::time_point now,
                                                  bool& first);

    // The path to the peer cannot carry a datagram: every message that is queued, sent or waiting
    // for a delivered confirmation ends (events are appended; the pending and queued ones with
    // datagram_exceeds_mtu), nothing is kept for retransmission, and the peer is refused for data.
    // Returns true when the peer was not refused before.
    bool refuse_path(std::vector<mdp::sender_window::event>& events);

    // Explicit reset toward this peer: a new, greater incarnation of ours, and the state of the old run dropped.
    void reset_run(uint64_t candidate_incarnation, std::vector<mdp::sender_window::event>& events);

    // ---- service -------------------------------------------------------------

    std::chrono::steady_clock::time_point last_heartbeat_sent = std::chrono::steady_clock::now(); // sender thread only

    // True (and the peer is marked evicted) when it is unpinned, not blacklisted,
    // silent for `silence` and holds no state at all. Who gives a record work, pins
    // it or blacklists it does so under mtx and looks at `evicted` there.
    bool evict_if_idle(std::chrono::steady_clock::time_point now, std::chrono::milliseconds silence);

    mdp::peer_stats stats_snapshot();

private:
    void apply(const std::vector<mdp::sender_window::event>& events);
    void drop_run_state(std::vector<mdp::sender_window::event>& events);
    void set_state(mdp::msg_id id, mdp::message_status from, mdp::message_status to);
};

// The peers of one instance, keyed by remote endpoint.
class peer_table
{
public:
    peer_table(const mdp::config& cfg,
               std::shared_ptr<mdp::reassembly_budget> budget,
               uint64_t incarnation,
               mdp::recovery_set* recovery) :
        cfg_(cfg), budget_(std::move(budget)), incarnation_(incarnation), recovery_(recovery)
    {
    }

    std::vector<std::shared_ptr<mdp_peer>> get_all_peers();

    std::shared_ptr<mdp_peer> get_peer_by_id(mdp::peer_id id);

    std::shared_ptr<mdp_peer> get_peer_by_addr(const mdp::endpoint& addr);

    // `created` (optional) tells whether the peer is new.
    std::shared_ptr<mdp_peer> get_or_create_peer(const mdp::endpoint& addr, bool* created = nullptr);

    // Removes an evicted peer from the table.
    void erase(const std::shared_ptr<mdp_peer>& peer);

    size_t size();

private:
    const mdp::config& cfg_;
    std::shared_ptr<mdp::reassembly_budget> budget_;
    const uint64_t incarnation_;
    mdp::recovery_set* const recovery_;
    mdp::peer_id last_peer_id_ = 0;
    std::map<mdp::endpoint, std::shared_ptr<mdp_peer>> peer_by_addr_;
    std::map<mdp::peer_id, std::shared_ptr<mdp_peer>> peer_by_id_;
    std::mutex peer_mutex_;
};
