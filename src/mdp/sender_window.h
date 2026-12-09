#pragma once

// sender_window: the reliable-delivery state of the data one instance sends to
// one peer. A pure state machine: no sockets, no threads, no clock; the time is
// an argument and what has to happen is returned.
//
//   pending            transmitted, not confirmed yet (retransmitted)
//
// The methods that say what has to happen have two forms: one appends to `actions` the caller keeps, which allocates
// nothing once they have grown, and one returns new ones.
//
// A message ends when the peer confirms it (event `delivered`), is given up, refused or ended by a restart; the
// window keeps no record of it after that.
//
// A message larger than one block (`params::block_size`) is pending until
// every one of its blocks is confirmed. Its blocks are handed out by take(), at
// most as many as the caller has room for, first those whose own deadline
// passed (selective retransmission: a block the peer's bitmap confirmed is
// never sent again), then blocks never sent, messages in order of their ids. A message is
// started (on_sent) before its first block is handed out: the caller may start later messages
// before the blocks of earlier ones are out, so that a message of one datagram does not wait for them.
//
// A datagram is in flight while it was sent and is not confirmed: in_flight() counts them for the caller's limit.
//
// Early retransmission (params::early_distance): when a message that many ids above a pending one is confirmed, the
// pending one is sent again at once, and a block likewise when a block that many numbers later is confirmed. Each is
// looked at once, and neither its deadline nor its count of retries changes.
//
// The watermark announced to the peer is (smallest pending id) - 1, or the last
// transmitted id when nothing is pending; it never decreases.

#include "blocks.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "memory.h"
#include "pending_store.h"
#include "wire.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <memory_resource>
#include <set>
#include <span>
#include <tuple>
#include <vector>

namespace mdp {

// The time the windows take (the stores of pending_store.h take the same).
using time_point = std::chrono::steady_clock::time_point;

// How many times its base the longest wait of a back-off is that doubles `doublings` times
// (config::max_backoff_doublings).
constexpr uint32_t backoff_factor(uint32_t doublings)
{
    return 1U << doublings;
}

// Wait after the k-th transmission of a message (or after the k-th send of an
// entry): base * 2^min(k, doublings).
inline std::chrono::milliseconds backoff(std::chrono::milliseconds base, uint32_t k, uint32_t doublings)
{
    return base * backoff_factor(std::min(k, doublings));
}

// Receives what the window learns about recovery (config::recovery_histograms), at the moment
// it learns it; every time is the window's own `now`. Called under the caller's lock of the
// window: an implementation takes no lock and does not call back.
class recovery_observer
{
public:
    recovery_observer() = default;
    recovery_observer(const recovery_observer&) = delete;
    recovery_observer& operator=(const recovery_observer&) = delete;
    recovery_observer(recovery_observer&&) = delete;
    recovery_observer& operator=(recovery_observer&&) = delete;
    virtual ~recovery_observer() = default;

    // A datagram is sent again; `waited` is the time since its previous transmission.
    virtual void retransmission(std::chrono::steady_clock::duration waited) = 0;

    // A block of a larger message reached the end of its message (confirmed or abandoned) after
    // being sent again `retries` times.
    virtual void block_retries(uint32_t retries) = 0;

    // A recovery episode ended: the first transmission of a datagram that had to be sent again to
    // the confirmation that left no message with a retransmission outstanding.
    virtual void recovered(std::chrono::steady_clock::duration took) = 0;

    // An episode ended with a message given up or ended by a restart.
    virtual void unrecovered() = 0;
};

// What the window takes and returns, whichever the form of its records.
struct sender_window_types
{
    using payload_ptr = std::shared_ptr<const buffer>;

    struct params
    {
        // A window built without a configuration takes the defaults of the keys.
        std::chrono::milliseconds retransmission_timeout = config{}.packet_retransmission_timeout;
        uint32_t max_retries = config{}.retransmission_retry_limit;
        uint32_t max_backoff_doublings = config{}.max_backoff_doublings;
        // Payload of a full datagram: a message larger than this is sent as blocks.
        uint64_t block_size = std::numeric_limits<uint64_t>::max();
        // How far the newest id waited for may be above the oldest (config::max_enqueued_packets): pending_ring grows to it.
        size_t id_span = config{}.max_enqueued_packets;
        // Early retransmission; 0: timers only.
        uint64_t early_distance = config{}.early_retransmission_distance;
        // Where the window's memory comes from.
        window_memory memory;
    };

    struct transmission
    {
        msg_id id = 0;
        payload_ptr payload;  // null for a message whose bytes the window was lent: lent() has them while it is pending
        uint32_t attempt = 0; // poll(): 1 is the first retransmission; take(): 0 is a first transmission
        uint32_t block = 0;
        bool multipart = false;
        bool early = false;    // sent again before its timer
        time_point previous{}; // NOLINT(readability-redundant-member-init): early only, when what it repeats was sent
    };

    enum class event_kind : uint8_t
    {
        delivered,            // confirmed by the peer
        timeout,              // abandoned after the retry limit (outcome unknown)
        refused_by_peer,      // the peer is closing and refused the message: known not delivered
        peer_restarted,       // the peer started a new run: the outcome is unknown
        datagram_exceeds_mtu, // a datagram to the peer did not fit the path MTU: the outcome is unknown
    };

    // Stamps (steady_clock) of the message an event ends, for the timing statistics: set
    // for delivered, timeout and peer_restarted events of messages that were sent.
    struct event
    {
        event_kind kind = event_kind::delivered;
        msg_id id = 0;
        // NOLINTBEGIN(readability-redundant-member-init): an event is made with these members left out, which
        // -Wmissing-field-initializers refuses without an initialiser here
        time_point queued_at{}; // the send() call (zero: not known to the window)
        time_point first_tx{};  // the message was taken for its first transmission
        // NOLINTEND(readability-redundant-member-init)
        uint64_t size = 0;    // payload bytes
        uint32_t retries = 0; // data datagrams of the message sent again (its blocks together)
        bool batch = false;   // what on_lent() was told
        // The bytes the window was lent for the message (on_lent()), which are the caller's again; null otherwise.
        const std::byte* lent = nullptr; // NOLINT(readability-redundant-member-init): see queued_at
    };

    struct actions
    {
        explicit actions(std::pmr::memory_resource* from = std::pmr::get_default_resource()) : retransmit(from), events(from) {}

        std::pmr::vector<transmission> retransmit;
        std::pmr::vector<event> events;
        uint32_t ignored_entries = 0; // entries for ids that are not waiting

        // Emptied, with the memory kept.
        void clear()
        {
            retransmit.clear();
            events.clear();
            ignored_entries = 0;
        }
    };
};

// `Store` keeps the records of the pending messages (pending_store.h).
template<class Store>
class basic_sender_window : public sender_window_types
{
public:
    explicit basic_sender_window(params p) :
        params_(p), pending_(p.id_span, p.memory), block_deadlines_(p.memory.nodes), emit_queue_(p.memory.nodes)
    {
    }

    // Where recovery is reported (null: nothing is tracked). Set before the window is used.
    void set_observer(recovery_observer* obs) { obs_ = obs; }

    // True when a message of `size` bytes is sent as blocks.
    [[nodiscard]] bool is_multipart(size_t size) const { return size > params_.block_size; }

    // The first transmission of `id` (ids are strictly increasing) happens now.
    // For a message sent as blocks nothing is transmitted yet: take() hands out
    // its blocks, and stamps the first transmission when it hands out the first. `queued_at` is the time of the
    // send() call, kept for the events; the first transmission is stamped `now`, or `queued_at` if that is later
    // (the round began before the call).
    // `prepared` is the record of the blocks of a message of more than one datagram, made by make_block_state() where a
    // refusal can be answered; without it the window makes one. `batch` is kept for the event that ends the message.
    void on_sent(msg_id id,
                 payload_ptr payload,
                 time_point now,
                 time_point queued_at = {},
                 block_state_ptr prepared = {},
                 bool batch = false);

    // The same for a message of one datagram whose `bytes` stay the caller's: the window keeps no more than where they
    // are, until the event that ends the message gives them back (event::lent).
    // `batch` is kept for the event that ends the message.
    void on_lent(msg_id id, std::span<const std::byte> bytes, time_point now, time_point queued_at = {}, bool batch = false);

    // The bytes lent for message `id`; empty when it is not pending or was not lent.
    [[nodiscard]] std::span<const std::byte> lent(msg_id id) const;

    // Message `id` was given up before it was ever transmitted: the ids up to it
    // are settled for the watermark (it never holds the watermark back).
    void skip(msg_id id) { last_sent_ = std::max(last_sent_, id); }

    // Entry words of a confirmation (wire::make_entry): received. Messages to send again early are in `retransmit`.
    void on_entries(std::span<const uint64_t> entries, time_point now, actions& a);
    actions on_entries(std::span<const uint64_t> entries, time_point now)
    {
        actions a;
        on_entries(entries, now, a);
        return a;
    }

    // The peer refused these ids (it is closing, closing notice): every one that is pending ends with
    // `refused_by_peer` and leaves the window (the watermark passes it); the others are ignored
    // (counted in ignored_entries).
    void refuse(std::span<const uint64_t> ids, time_point now, actions& a);
    actions refuse(std::span<const uint64_t> ids, time_point now)
    {
        actions a;
        refuse(ids, now, a);
        return a;
    }

    // Number of blocks of pending message `id` sent as blocks (0: not pending, or
    // a single-packet message): the length of the bitmap of its blocks entry.
    [[nodiscard]] uint32_t block_count(msg_id id) const;

    // A blocks entry: the blocks with a bit set in `bits` (all blocks of the
    // message, from block 0) are present at the peer. An entry that does not fit
    // the message is ignored (counted in ignored_entries).
    void on_block_entry(msg_id id, std::span<const std::byte> bits, time_point now, actions& a);
    actions on_block_entry(msg_id id, std::span<const std::byte> bits, time_point now)
    {
        actions a;
        on_block_entry(id, bits, now, a);
        return a;
    }

    // Retransmissions of single-packet messages that are due and messages to
    // abandon (events).
    void poll(time_point now, actions& a);
    actions poll(time_point now)
    {
        actions a;
        poll(now, a);
        return a;
    }

    // At most `max` blocks to transmit now: those whose deadline passed
    // (retransmissions), then never-sent ones (`retransmit`, attempt 0), at most `max_new` of them. Their
    // deadlines start now. A message with a due block whose retries are used up
    // is abandoned (event `timeout`, all its state erased) when that block is reached.
    void take(time_point now, size_t max, size_t max_new, actions& a);
    actions take(time_point now, size_t max, size_t max_new = std::numeric_limits<size_t>::max())
    {
        actions a;
        take(now, max, max_new, a);
        return a;
    }

    // True while a started message has a block never handed out.
    [[nodiscard]] bool blocks_waiting();

    // The peer started a new run (or the state toward it is reset): every pending
    // message ends with `peer_restarted` (its outcome is unknown); all
    // deadlines are gone. Ids continue: the watermark becomes the last id sent. `pending_kind` is
    // the event of the pending messages (peer_restarted, or datagram_exceeds_mtu when the path to
    // the peer cannot carry a datagram).
    void abandon_all(time_point now, event_kind pending_kind, actions& a);
    actions abandon_all(time_point now, event_kind pending_kind = event_kind::peer_restarted)
    {
        actions a;
        abandon_all(now, pending_kind, a);
        return a;
    }

    // True while `block` of message `id` is waiting for a confirmation.
    [[nodiscard]] bool block_wanted(msg_id id, uint32_t block) const;

    // A datagram to be sent again early (on_entries(), on_blocks()) is being sent: counts it. False, and nothing is
    // counted, when what it would repeat has been confirmed or has ended since: then it is not to be sent.
    [[nodiscard]] bool take_early(const transmission& t, time_point now);

    // The watermark to announce. Non-decreasing: when the computed value would
    // decrease (which means the window was misused) the earlier value is kept
    // and the anomaly counted.
    uint64_t watermark();

    [[nodiscard]] size_t pending() const { return pending_.size(); }
    // Datagrams sent and not confirmed: pending messages of one datagram, and blocks sent and not reported.
    [[nodiscard]] size_t in_flight() const { return pending_.size() - multipart_pending_ + block_deadlines_.size(); }
    [[nodiscard]] bool empty() const { return pending_.size() == 0; }
    [[nodiscard]] uint64_t last_sent() const { return last_sent_; }
    [[nodiscard]] uint64_t anomalies() const { return anomalies_; }

    // The earliest time at which poll() has something to do; time_point::max() if none.
    [[nodiscard]] time_point next_deadline() const;

    // Blocks of pending messages never transmitted yet.
    [[nodiscard]] size_t blocks_unsent() const;

private:
    using block_state = sender_block_state;
    using entry = sender_entry;

    params params_;
    Store pending_; // the messages waited for, and the order of the deadlines of those of one datagram
    std::pmr::set<std::tuple<time_point, msg_id, uint32_t>> block_deadlines_;
    std::pmr::deque<msg_id> emit_queue_; // messages with blocks never sent, in order
    uint64_t last_sent_ = 0;
    uint64_t watermark_ = 0;
    uint64_t anomalies_ = 0;
    size_t multipart_pending_ = 0; // pending messages sent as blocks
    msg_id max_confirmed_ = 0;     // the highest id an entry confirmed
    msg_id early_next_ = 1;        // ids below it were looked at for an early retransmission

    void send_singles_early(actions& a);
    void send_blocks_early(msg_id id, entry& e, actions& a);

    // Recovery tracking (only with an observer). An episode is open while a message with a
    // retransmission is pending; it starts at the first transmission of the first datagram that
    // had to be sent again.
    recovery_observer* obs_ = nullptr;
    size_t retried_pending_ = 0;
    time_point episode_start_;
    bool episode_failed_ = false;
    void note_retransmission(entry& e, time_point previous, bool first_of_datagram, time_point now);
    void end_tracking(const entry& e, bool confirmed, time_point now);

    void settle(msg_id id, time_point now, actions& a); // pending -> ended, event `delivered`
    void erase_deadlines(msg_id id, const entry& e);
    void abandon(msg_id id, time_point now, actions& a);
    static event ended(event_kind kind, msg_id id, const entry& e);
    // The record of the first transmission of `id`; false when the id is not above the last.
    bool begin(msg_id id, time_point queued_at, entry& e);
    void add_single(msg_id id, entry&& e, time_point now);
    void add_multipart(msg_id id, entry&& e, block_state_ptr prepared);
};

// unused-symbol-ok: both forms are instantiated in sender_window.cc; the build uses one, the test of the windows both
extern template class basic_sender_window<pending_map>;
// unused-symbol-ok: see the line above
extern template class basic_sender_window<pending_ring>;

// The record of the blocks of a message of `message_size` bytes (more than one block), made in `from`. Throws what `from`
// throws when it has no room.
block_state_ptr make_block_state(size_t message_size, size_t block_size, std::pmr::memory_resource* from);

// The form a context uses: the build option sender_window.
#ifdef MDP_SENDER_WINDOW_RING
using sender_window = basic_sender_window<pending_ring>;
#else
using sender_window = basic_sender_window<pending_map>;
#endif

} // namespace mdp
