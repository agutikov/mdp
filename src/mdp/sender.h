#pragma once

// Sender: packet preparation and the sendmmsg loop.

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "stat_counters.h"
#include "wire.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <sys/socket.h>
#include <sys/uio.h>
#include <thread>
#include <vector>

namespace mdp {

struct mdp_peer;

// One datagram of the sender: iovecs of the serialized header and the payload.
struct mdp_iovecs
{
    iovec header_iovec;
    iovec payload_iovec;
};

static_assert(sizeof(mdp_iovecs) == 2 * sizeof(iovec), "mdp_iovecs has no padding");

// Class, owning peer and the number of retransmitted confirmation entries of a
// prepared datagram.
struct tx_tag
{
    wire::pkt_class cls = wire::pkt_class::data;
    mdp_peer* peer = nullptr; // the datagram's peer: never null in a prepared datagram
    uint32_t retransmitted_entries = 0;
    bool retransmission = false; // a data datagram sent again
    bool early = false;          // sent again before its timer
    bool block = false;          // a block of a message larger than one datagram
    bool segmentable = true;     // may share one message to the kernel with its neighbours (UDP_SEGMENT)
};

// How the send thread waits for work. A round that found nothing to send waits here; whoever publishes work for the send
// thread (the application's send(), the receive thread, start and stop) calls notify() after publishing it. The wait is
// left at once by a notification and after `max_wait` at the latest, so every deadline is met as late as the length of the
// wait and a notification that is missed costs `max_wait`.
//
// `pending_` says that work was published since the send thread last looked; it is cleared at the top of every round,
// before the queues are read. `asleep_` says that the send thread is in the wait or entering it. A notifier publishes,
// then sets `pending_` (a read-modify-write: the full barrier between its publication and its read of `asleep_`), and
// calls only when the thread is asleep; the thread sets `asleep_`, then reads `pending_` (the same barrier), so either
// the notifier sees `asleep_` or the thread sees `pending_`. A notifier that finds `pending_` set does nothing more: the
// thread has not looked since and will see its work too, so a busy thread, and one that was notified and has not yet
// run, are not notified again.
class sender_wake
{
public:
    // For any thread: the work is published; makes the send thread's next round (or its wait) start now.
    void notify() const
    {
        if (pending_.exchange(true, std::memory_order_seq_cst)) {
            return;
        }
        if (asleep_.load(std::memory_order_seq_cst)) {
            wake();
        }
    }

    // For any thread, from request_stop(): the same, also when `pending_` is already set (the thread may be about to
    // clear it after the flag it must see was stored).
    void notify_stop() const
    {
        pending_.store(true, std::memory_order_seq_cst);
        if (asleep_.load(std::memory_order_seq_cst)) {
            wake();
        }
    }

    // The send thread, at the top of a round: what is published after this is for the next round.
    void begin_round() { pending_.exchange(false, std::memory_order_seq_cst); }

    // The send thread, after a round that found nothing: waits for a notification, at most `max_wait`; the wait is not
    // entered when work was published since the round began (during the round or a pause before this call: a notification
    // then costs no system call and only marks the work), or `stop` is set.
    void wait(std::chrono::nanoseconds max_wait, const std::atomic<bool>& stop)
    {
        asleep_.store(true, std::memory_order_seq_cst);
        if (!pending_.load(std::memory_order_seq_cst) && !stop.load(std::memory_order_acquire)) {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, max_wait, [&] {
                return pending_.load(std::memory_order_seq_cst) || stop.load(std::memory_order_acquire);
            });
        }
        asleep_.store(false, std::memory_order_seq_cst);
    }

private:
    // The lock taken and released between a notifier's store and its notification: the thread tests `pending_` under
    // the mutex, so it either sees the store or is already waiting when the notification comes.
    void wake() const
    {
        {
            std::scoped_lock lock(mutex_);
        }
        cv_.notify_one();
    }

    // Mutable: a notification is a call on the instance that a const caller (send() takes a const instance) may make.
    mutable std::atomic<bool> pending_{ false };
    mutable std::atomic<bool> asleep_{ false };
    mutable std::mutex mutex_;
    mutable std::condition_variable cv_;
};

// Whether the send thread pauses before its next wait (config::send_wait): `sent` datagrams went since the last wait
// was entered, `cycle` ago, and the wait before this one lasted `waited`. With each policy that pauses, work that arrives
// meanwhile is sent in one call instead of one call, one wake-up and one sleep for each few datagrams: a sender that is
// notified at once at a high rate spends more on its own round trips than the batching it lost saved.
inline bool sender_gathers(const config& cfg, size_t sent, std::chrono::nanoseconds cycle, std::chrono::nanoseconds waited)
{
    switch (cfg.send_wait) {
        case send_wait_policy::gather_by_rate:
            return sent >= cfg.send_wait_min_datagrams &&
                   cycle < cfg.send_wait_interval * static_cast<std::chrono::microseconds::rep>(sent);
        case send_wait_policy::gather_after_short_wait:
            return waited < cfg.send_wait_interval;
        case send_wait_policy::gather_after_round:
            return sent >= cfg.send_wait_min_datagrams;
        case send_wait_policy::no_gather:
        case send_wait_policy::fixed_sleep:
            break;
    }
    return false;
}

struct sender_state
{
    static constexpr std::chrono::milliseconds max_idle_wait{ 1 };     // the longest wait of a round with nothing to send
    static constexpr std::chrono::milliseconds eviction_period{ 100 }; // between two looks for idle peers

    const size_t datagram_slots; // datagrams prepared in one round, at most (config::send_slots)
    size_t msg_count = 0;        // datagrams prepared in this round
    std::vector<struct mmsghdr> messages;

    // Payload of a full datagram (block_size).
    size_t payload_max_size;

    // Scratch space for one whole datagram (the packet filter reads datagrams).
    buffer scratch;

    // Per datagram slot: its serialized header and its payload area.
    buffer header_store;
    buffer payload_store;
    std::vector<mdp_iovecs> iovecs;

    // With config::send_from_payload the payload iovec of a data datagram points into the message's buffer, and the slot
    // holds that buffer until the datagrams of the round have been given to the kernel: a confirmation that arrives
    // between preparing and sending ends the message and would free it. Empty without the key.
    std::vector<std::shared_ptr<const buffer>> pinned;

    // What each prepared datagram is, for the counters when it is sent.
    std::vector<tx_tag> tags;

    // The datagrams of this round that are sent (the prepared ones minus those a
    // packet filter dropped or held back, plus delayed ones that are due).
    std::vector<struct mmsghdr> batch;
    std::vector<tx_tag> batch_tags;

    // Segmentation offload (UDP_SEGMENT): consecutive datagrams of the batch for one peer that have the same size (the last one
    // may be shorter) go to the kernel as one message that it cuts into datagrams again, so that the datagrams on the wire are
    // the same and the kernel's work per datagram is smaller. `gso_messages` are those messages, `gso_datagrams` the datagrams
    // of each. A datagram of a message longer than config::send_segmentation_max_message stays a message of its own
    // (tx_tag::segmentable). A kernel or device that does not take segmentation turns it off for good (`segmentation`).
    static constexpr size_t gso_max_segments = 64; // UDP_MAX_SEGMENTS of the kernel
    static constexpr size_t gso_max_bytes = 65507; // the largest UDP payload
    bool segmentation;
    struct gso_control
    {
        alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(uint16_t))> raw{};
    };
    std::vector<struct mmsghdr> gso_messages;
    std::vector<size_t> gso_datagrams;
    std::vector<iovec> gso_iovecs;
    std::vector<gso_control> gso_controls;

    // Datagrams a packet filter holds back, by release time; and the ones
    // released this round (their addresses and storage are used by `batch`).
    struct held_datagram
    {
        std::shared_ptr<mdp_peer> peer;
        tx_tag tag;
        buffer datagram;
    };
    std::multimap<std::chrono::steady_clock::time_point, held_datagram> held;
    std::deque<held_datagram> released;

    std::chrono::steady_clock::time_point next_eviction_check;

    sender_wake wake;
    std::chrono::steady_clock::time_point wait_entered; // when the send thread last began to wait
    size_t sent_since_wait = 0;                         // datagrams sent since then
    std::chrono::nanoseconds last_wait{ 0 };            // how long it lasted (kept for gather_after_short_wait)

    size_t msg_confirms_capacity; // words of entries that a confirmation datagram holds

    std::span<std::byte, wire::header_size> header_of(size_t i)
    {
        return std::span<std::byte, wire::header_size>(header_store.data() + (i * wire::header_size), wire::header_size);
    }
    std::span<std::byte> payload_area(size_t i) { return payload_store.span().subspan(i * payload_max_size, payload_max_size); }

    sender_state(const sender_state&) = delete;
    sender_state& operator=(const sender_state&) = delete;
    sender_state(sender_state&&) = delete;
    sender_state& operator=(sender_state&&) = delete;
    ~sender_state() = default;

    explicit sender_state(const config& cfg) :
        datagram_slots(cfg.send_slots), messages(datagram_slots), payload_max_size(cfg.block_size),
        scratch(wire::header_size + cfg.block_size), header_store(datagram_slots * wire::header_size),
        payload_store(datagram_slots * payload_max_size), iovecs(datagram_slots),
        pinned(cfg.send_from_payload ? datagram_slots : 0), tags(datagram_slots), segmentation(cfg.send_segmentation),
        msg_confirms_capacity((payload_max_size / sizeof(uint64_t)) - wire::confirmation_prefix_words)
    {
        // As large as a batch gets: no round allocates.
        batch.reserve(datagram_slots);
        batch_tags.reserve(datagram_slots);
        if (segmentation) {
            gso_messages.reserve(datagram_slots);
            gso_datagrams.reserve(datagram_slots);
            gso_iovecs.reserve(2 * datagram_slots);
            gso_controls.resize(datagram_slots);
        }
        for (size_t i = 0; i < datagram_slots; i++) {
            messages[i] = {};
            messages[i].msg_hdr.msg_iov = &iovecs[i].header_iovec;
            messages[i].msg_hdr.msg_iovlen = 2;
            iovecs[i].payload_iovec.iov_base = payload_area(i).data();
            iovecs[i].payload_iovec.iov_len = 0;
            iovecs[i].header_iovec.iov_base = header_of(i).data();
            iovecs[i].header_iovec.iov_len = wire::header_size;
        }
    }
};

void sender_thread_loop(context::impl& inst);

} // namespace mdp
