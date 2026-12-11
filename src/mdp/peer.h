#pragma once

// Peers: per-peer state and the peer table.
//
// The protocol state of a record (what is waiting to be sent, the windows, the incarnations) is the engine's; another
// thread reads or changes it only while it holds the instance's engine lock (engine.h). What the application hands
// over goes through `send_queue`, whose producers hold `mtx`, the producer lock; the engine takes `mtx` only for what
// must not happen while a message is queued: eviction, a refused path and the seal. The rest is atomic.

#include "block_list.h"
#include "function_ref.h"
#include "mdp/batch.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "memory.h"
#include "memory_plan.h"
#include "payload_memory.h"
#include "queue.h"
#include "receiver_window.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "states.h"
#include "timing.h"
#include "wake.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <vector>

namespace mdp {

// The memory of the instance that its peers' records are made from (instance_memory.h).
struct peer_environment
{
    peer_environment(unit_pool& parts,
                     node_pool& records,
                     std::pmr::memory_resource& larger,
                     slot_pool& message_slots,
                     block_source& send_pool,
                     block_source& reassembly_pool,
                     const memory_plan& the_plan) :
        units(parts), nodes(records), large(larger), slots(message_slots), send_blocks(send_pool),
        reassembly_blocks(reassembly_pool), plan(the_plan)
    {
    }
    // NOLINTBEGIN(cppcoreguidelines-avoid-const-or-ref-data-members): the pools belong to the instance, which outlives every
    // peer
    unit_pool& units;                 // a peer's part
    node_pool& nodes;                 // the records themselves and the nodes of the peer table
    std::pmr::memory_resource& large; // the records of larger messages: tables, bitmaps and states
    slot_pool& slots;                 // message slots
    block_source& send_blocks;        // the blocks of larger messages to send
    block_source& reassembly_blocks;  // the blocks of larger messages being received
    // The bytes the senders of records that are gone had copied in (statistics `copies`): what a record counted is added
    // here when it is destroyed.
    mutable std::atomic<uint64_t> copied_in_retired{ 0 };
    // The bytes the engine placed into blocks and delivery blocks (statistics `copies`), written under the engine lock.
    mutable std::atomic<uint64_t> copied_placed{ 0 };
    const memory_plan& plan;
    // NOLINTEND(cppcoreguidelines-avoid-const-or-ref-data-members)
};

struct mdp_peer : std::enable_shared_from_this<mdp_peer>
{
    using payload_ptr = std::shared_ptr<const buffer>;

    // Throws peer_limit_error when no part of the region is free for the peer, std::bad_alloc when a part is too small
    // for its arrays (the plan made it large enough: a defect).
    mdp_peer(peer_id own_id,
             endpoint remote,
             const config& cfg,
             std::shared_ptr<reassembly_budget> budget,
             uint64_t incarnation,
             recovery_set* of_instance,
             const peer_environment& env);

    // The peer's part of the region. First, so that the last of the members to go: what is made of it goes before.
    peer_memory memory;

    ~mdp_peer()
    {
        copied_in_retired.fetch_add(copied_in.load(std::memory_order_relaxed) +
                                        copied_in_blocks.load(std::memory_order_relaxed),
                                    std::memory_order_relaxed);
    }
    mdp_peer(const mdp_peer&) = delete;
    mdp_peer& operator=(const mdp_peer&) = delete;
    mdp_peer(mdp_peer&&) = delete;
    mdp_peer& operator=(mdp_peer&&) = delete;

    const peer_id id;
    const endpoint addr;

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
    const pmr_ptr<latency_set> latency;

    // The recovery distributions of this peer; null when config::recovery_histograms is off.
    const pmr_ptr<recovery_set> recovery;
    recovery_set* const instance_recovery; // the instance's, same condition
    pmr_ptr<recovery_tap> tap;             // what the sender window reports to

    // Larger messages: where the records of the blocks of one are made, the pool of the blocks, and the size of a block.
    std::pmr::memory_resource* const large;
    block_source& send_blocks;
    const size_t block_bytes;
    // Bytes send() copied into this peer's slots and blocks, written under `mtx` (statistics `copies`); at the end they are
    // added to the instance's count of records that are gone.
    std::atomic<uint64_t> copied_in{ 0 };
    // The same for the blocks of larger messages, which are copied before the lock is taken: added up with fetch_add().
    std::atomic<uint64_t> copied_in_blocks{ 0 };
    std::atomic<uint64_t>& copied_in_retired;

    // Received messages of this peer that are not yet the application's: those that entered the instance's delivery
    // queue (written under the engine lock) less those that receive() has handed over or stop() has dropped (added by
    // the consumers). Eviction waits for zero.
    std::atomic<uint64_t> delivery_in{ 0 };
    std::atomic<uint64_t> delivery_out{ 0 };
    [[nodiscard]] uint64_t delivery_queue_length() const
    {
        const uint64_t out = delivery_out.load(std::memory_order_acquire);
        return delivery_in.load(std::memory_order_relaxed) - out;
    }

    // ---- what send() touches -------------------------------------------------

    struct queued_message
    {
        msg_id id = 0;
        std::byte* slot = nullptr; // the payload of a message of one datagram, in its slot; null for a larger message
        uint32_t size = 0;         // payload bytes
        bool batch = false;        // committed by the sender object: its end is reported to it
        payload_ptr whole;         // a larger message
        time_point queued_at;
        block_state_ptr blocks; // a larger message: its record of the blocks, made by send()
    };

    std::mutex mtx;        // the producer lock
    bool evicted = false;  // set under mtx by eviction; the peer is then out of the table
    bool sealed = false;   // set under mtx: the instance is stopping, enqueue() takes nothing more
    uint64_t last_id = 0;  // last id given by enqueue() (under mtx)
    uint64_t accepted = 0; // messages enqueue() took (under mtx)
    // From enqueue() to the engine, which moves them to out_queue.
    spsc_ring<queued_message> send_queue;
    // Messages that reached an outcome (written under the engine lock): accepted - ended are queued or unconfirmed.
    std::atomic<uint64_t> ended{ 0 };
    message_states_table sent_states;
    // Where the messages of one datagram wait (payload_memory.h); the producer takes under mtx.
    message_slots slots;

    // ---- sending (the engine's) ----------------------------------------------

    ring_queue<queued_message> out_queue;
    size_t queued_single = 0; // messages of out_queue that are one datagram
    sender_window swin;
    ring_queue<sender_window::transmission> backlog; // retransmissions waiting for a datagram of a round; at most the span
    // When something sent to the peer was last confirmed, or the peer was established (config::max_datagrams_in_flight).
    time_point confirmed_at;
    size_t block_share_carry = 0; // hundredths of a place in flight the blocks are owed
    uint64_t anomalies_reported = 0;
    uint64_t beyond_seen = 0; // datagrams of the peer beyond its window of ids, and when the log says so next
    uint64_t beyond_warn_at = 1;
    uint64_t backlog_dropped = 0; // retransmissions the backlog had no place for (it has as many as ids in the window)

    // The context is gone and its engine stopped: lets go of every message queued or unconfirmed, so that what they hold (the
    // blocks of a larger message hold this record) does not keep the record alive in a cycle.
    void release_messages();

    // Takes the first queued message out of out_queue.
    queued_message pop_queued();

    // Moves what enqueue() handed over into out_queue.
    void take_send_queue();

    // Whether anything that send() took is still to be transmitted (for the first time or again).
    [[nodiscard]] bool holds_unsent() const { return !send_queue.empty() || !out_queue.empty() || !backlog.empty(); }

    enum class enqueue_result : uint8_t
    {
        ok,
        full,         // queued + unconfirmed messages reached the limit
        exhausted,    // ids passed 2^53
        evicted,      // the record left the table: nothing would ever send what it queued
        sealed,       // the instance is stopping: nothing would ever end what it queued
        path_refused, // the largest datagram does not fit the path (mtu_refused): nothing is sent to the peer, so nothing is
                      // queued
        no_memory,    // the memory of larger messages has no room for the record of the message's blocks
    };
    // Queues a message and gives it the next id. A message of one datagram is copied into a slot; a larger one is kept
    // in `whole`, the list of its blocks, which holds `payload` (a size and no bytes).
    enqueue_result enqueue(std::span<const std::byte> payload, const payload_ptr& whole, size_t max_messages, msg_id& id_out);

    // A message of several blocks claimed by a sender object: the claim is held (it counts against max_messages), a slot
    // too when `slot` is not null (a message of one datagram); then commit_blocks() sends a list, or the claim ends
    // uncommitted (drop_claim()). The slot of a message of one datagram is sent by commit().
    send_status claim_message(std::byte** slot, size_t max_messages);
    void drop_claim(std::byte* slot);
    commit_result commit_blocks(const std::shared_ptr<block_list>& list, uint64_t bytes);
    enqueue_result enqueue(const payload_ptr& payload, size_t max_messages, msg_id& id_out)
    {
        return enqueue(payload->cspan(), payload, max_messages, id_out);
    }

    struct tx_item
    {
        msg_id id = 0;
        std::byte* slot = nullptr; // the payload of a message of one datagram, in its slot
        uint32_t size = 0;         // payload bytes of the message
        payload_ptr whole;         // otherwise the message
        bool retransmission = false;
        bool multipart = false; // one block of the message, not the whole message
        uint32_t block = 0;
        bool early = false; // a retransmission before its timer
    };
    // The bounds of one round for one peer.
    struct round_limits
    {
        size_t room = 0;          // datagrams
        size_t block_reserve = 0; // of them, what the blocks keep while a message waits in the queue
        size_t block_share_percent = 0;
        size_t max_span = 0;      // config::max_enqueued_packets
        size_t max_in_flight = 0; // config::max_datagrams_in_flight; 0: no limit
    };
    // What to transmit now (at most `room` datagrams): retransmissions that are
    // due, then queued messages (in order) while the span last sent - watermark is below `max_span`, and
    // the blocks of larger messages already started. While a message waits in the queue and blocks wait to be
    // sent, the blocks keep `block_reserve` datagrams of the room (at most the room left): the queued
    // messages are started with what is more, and a larger message is started ahead of its predecessor's
    // blocks only when a message of one datagram waits behind it. `block_reserve` of the whole room
    // sends every block of the started messages before the next queued message.
    // First transmissions also stay within `max_in_flight`; when that leaves fewer than `room`, the blocks keep
    // `block_share_percent` of what it leaves.
    // Events (timeouts) go to `events`.
    void collect_tx(time_point now,
                    const round_limits& limits,
                    std::vector<tx_item>& items,
                    std::vector<sender_window::event>& events);

    // The peer is closing (its closing notice arrived): messages queued for it end refused
    // without being sent, and its watermark is announced at every advance. Cleared when the peer restarts.
    bool closing = false;
    uint64_t announced_watermark = 0;                       // the watermark of the last service datagram prepared for the peer
    std::chrono::steady_clock::time_point last_notice_sent; // our last closing notice to the peer
    bool notice_gone = false; // a round that held a closing notice to the peer has been sent: stop() waits for it

    // What the window says has to happen, kept for its memory.
    sender_window::actions window_actions;
    sender_window::actions notice_actions; // the messages a closing notice refused

    // The entries of a confirmation from the peer; events to publish are returned, and last until the next call that
    // hands this record entries or collects what to send. Early retransmissions that it brings go to the backlog.
    const sender_window::actions& on_entries(std::span<const uint64_t> entries, time_point now);

    // Blocks of our message `message` that is pending as blocks (0: none): the bitmap size of its entry.
    uint64_t block_count(msg_id message) const;
    // A blocks entry (progress of a message sent as blocks).
    const sender_window::actions& on_block_entry(const wire::entry_view& e, time_point now);

    // Any thread, without a lock.
    [[nodiscard]] message_status state_of(msg_id message) const { return sent_states.get(message); }
    [[nodiscard]] std::vector<message_info> states() const;

    // Window anomalies detected since the last call.
    uint64_t take_anomalies();

    // ---- receiving ---------------------------------------------------------

    receiver_window rwin;
    uint64_t max_id_seen = 0;
    // Stale data from this peer, for the rate-limited warning.
    uint64_t stale_seen = 0;
    uint64_t stale_warn_at = 1;

    // ---- incarnations ----------------------------------------------------------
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
    // A confirmation (hello, heartbeat) is due now: the peer does not know our incarnation yet, or we
    // just learned its own (also set by a stop() that begins to close).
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
    // confirmation. Events (messages ended by a
    // restart) are appended.
    observation observe(uint64_t author, uint64_t answers, std::vector<sender_window::event>& events);

    // A closing notice from the peer (`o` is what observe() said about it): the peer is marked closing, and
    // when the notice answers this run the pending messages it names end as refused. Events are returned.
    struct closing_notice
    {
        const sender_window::actions* actions = nullptr; // the peer's own, which last until the next call that fills them
        bool first = false;                              // the first notice of this run of the peer
    };
    closing_notice on_closing_notice(const observation& o, std::span<const uint64_t> ids, time_point now);

    // The path to the peer cannot carry a datagram: every message that is queued or sent
    // and not confirmed ends (events are appended; with datagram_exceeds_mtu), nothing is kept for retransmission, and the peer
    // is refused for data. Returns true when the peer was not refused before.
    bool refuse_path(std::vector<sender_window::event>& events);

    // Explicit reset toward this peer: a new, greater incarnation of ours, and the state of the old run dropped.
    void reset_run(uint64_t candidate_incarnation, std::vector<sender_window::event>& events);

    // ---- service -------------------------------------------------------------

    std::chrono::steady_clock::time_point last_heartbeat_sent = std::chrono::steady_clock::now();

    // True (and the peer is marked evicted) when it is unpinned, not blacklisted,
    // silent for `silence` and holds no state at all. Who gives a record work, pins
    // it or blacklists it does so under mtx and looks at `evicted` there.
    bool evict_if_idle(std::chrono::steady_clock::time_point now, std::chrono::milliseconds silence);

    peer_stats stats_snapshot();

private:
    // What follows from ended messages: their slots come back and they are counted.
    void apply(std::span<const sender_window::event> events);
    void ends(uint64_t messages) { ended.store(ended.load(std::memory_order_relaxed) + messages, std::memory_order_release); }
    // The parts of collect_tx(). The first ends the queued messages that will not be sent and says whether
    // anything is to be sent; the second takes the retransmissions that wait for a datagram and returns the room left;
    // the third bounds the first transmissions of the round by the places free in flight.
    bool end_unsendable(time_point now, size_t max_in_flight, std::vector<sender_window::event>& events);
    size_t send_backlog(time_point now, size_t room, std::vector<tx_item>& items);
    void keep_within_flight(const round_limits& limits, size_t& room, size_t& block_reserve);
    // Ends the messages at the head of the queue for which `due` holds, none of them ever sent: each
    // becomes `status` and is reported by an event of `kind`.
    template<class Due>
    void end_queued(message_status status, sender_window::event_kind kind, std::vector<sender_window::event>& events, Due due);
    void drop_run_state(std::vector<sender_window::event>& events);
    // What the window says to send again goes to the backlog.
    void to_backlog();

public:
    // ---- what a batch_sender touches (batch.h) -------------------------------
    // Last in the record and on lines of its own: with these fields between the ones above, send() and the engine lost
    // a fifth of their rate to the changed layout.

    // Under mtx: a sender object is open (the record is then not evicted), and the slots it holds.
    alignas(payload_memory::line) bool sender_open = false;
    size_t claimed = 0;
    // The sender object's alone: messages it committed, and those of them completed() has handed out.
    uint64_t committed = 0;
    uint64_t reported = 0;
    // How committed messages ended: from whoever holds the engine lock to the sender object.
    spsc_ring<completion> completions; // as many places as messages: a range holds one message or more
    sleepers done;                     // completed() with a timeout waits here

    // Appends slots to `held` until it has `want` from `first` on, or there is no room: `max_messages` bounds the
    // messages queued or unconfirmed and the slots held, and, apart from that, the committed messages whose end was not
    // read and the slots held. The reason when none is held.
    send_status claim(std::vector<send_slot>& held, size_t first, size_t want, size_t max_messages);
    // Queues the first `n` of `held` and gives them the next ids; the caller removes the `count` accepted.
    commit_result commit(std::span<const send_slot> held, size_t n, size_t capacity);
    // The sender object goes: its slots are free again.
    void close_sender(std::span<const send_slot> held);

    // No message is taken from now on; the ones taken before are in send_queue or further.
    void seal()
    {
        std::scoped_lock lock(mtx);
        sealed = true;
    }
};

// The peers of one instance, keyed by remote endpoint.
class peer_table
{
public:
    peer_table(const config& cfg,
               std::shared_ptr<reassembly_budget> budget,
               uint64_t incarnation,
               recovery_set* recovery,
               const peer_environment& env) :
        cfg_(cfg), budget_(std::move(budget)), incarnation_(incarnation), recovery_(recovery), env_(env),
        peer_by_addr_(&env.nodes), peer_by_id_(&env.nodes)
    {
    }

    // Every peer, in the order of their ids.
    std::vector<std::shared_ptr<mdp_peer>> get_all_peers() const;
    // The same, into `out`, which is emptied first: a caller that keeps it allocates nothing once it has grown.
    void get_all_peers(std::vector<std::shared_ptr<mdp_peer>>& out) const;

    std::shared_ptr<mdp_peer> get_peer_by_id(peer_id id) const;

    std::shared_ptr<mdp_peer> get_peer_by_addr(const endpoint& addr) const;

    // A record of the table, and whether the call made it.
    struct lookup
    {
        std::shared_ptr<mdp_peer> peer;
        bool created = false;
    };
    // `prepare` is run on a record the call makes, before any other thread can find it; it runs under the table's lock and
    // must not call into the table.
    // True when no part of the region is free for another record: a datagram from an unknown address is dropped then,
    // without making the record (and the exception) that get_or_create_peer() would throw.
    bool full() const { return env_.units.in_use() >= env_.units.count(); }

    // Throws peer_limit_error when no part of the region is free for a record.
    lookup get_or_create_peer(const endpoint& addr, function_ref<void(mdp_peer&)> prepare = {});

    // Removes an evicted peer from the table.
    void erase(const std::shared_ptr<mdp_peer>& peer);

    // Seals every record (mdp_peer::seal), and every record made from now on.
    void seal();

    size_t size() const;

    // Changes whenever a record is added or removed: whoever keeps records looks again then.
    uint64_t generation() const { return generation_.load(std::memory_order_acquire); }

private:
    const config& cfg_;
    std::shared_ptr<reassembly_budget> budget_;
    const uint64_t incarnation_;
    recovery_set* const recovery_;
    const peer_environment& env_;
    peer_id last_peer_id_ = 0;
    std::pmr::map<endpoint, std::shared_ptr<mdp_peer>> peer_by_addr_;
    std::pmr::map<peer_id, std::shared_ptr<mdp_peer>> peer_by_id_;
    mutable std::mutex peer_mutex_;
    std::atomic<uint64_t> generation_{ 1 };
    bool sealed_ = false; // under peer_mutex_
};

} // namespace mdp
