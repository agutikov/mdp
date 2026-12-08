// The record of one peer, driven directly.
//
// Idle eviction against work that arrives while it happens (the interleaving of the engine and a call laid out by hand):
// a record that is evicted accepts no message, and one that was pinned or blacklisted before the engine
// could mark it is not evicted. How long a message waits for a peer that never answered: the sum of the waits of
// the retransmissions, for any retry limit.
#include "check.h"

#include "mdp/context.h"
#include "peer.h"

#include <chrono>
#include <cstdint>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static std::shared_ptr<mdp::mdp_peer> idle_record(const mdp::config& cfg)
{
    return std::make_shared<mdp::mdp_peer>(
        0,
        mdp::resolve("127.0.0.1", "9"),
        cfg,
        std::make_shared<mdp::reassembly_budget>(cfg.max_reassembly_bytes, cfg.max_incomplete_messages),
        1,
        nullptr);
}

static void evicted_record_takes_no_message()
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    const auto payload = std::make_shared<const mdp::buffer>(100);
    CHECK(p->evict_if_idle(std::chrono::steady_clock::now() + 1h, 1s));
    mdp::msg_id id = 0;
    CHECK(p->enqueue(payload, 10, id) == mdp::mdp_peer::enqueue_result::evicted);
    CHECK_EQ(id, mdp::msg_id{ 0 });
    CHECK(!p->holds_unsent());
}

// The path was refused between the check in send() and the enqueue: the message is refused, not queued behind a queue that
// refuse_path() already ended (nothing sends to a refused peer, so it would never get an outcome).
static void no_message_is_queued_after_the_path_was_refused()
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    std::vector<mdp::sender_window::event> events;
    CHECK(p->refuse_path(events));
    mdp::msg_id id = 0;
    CHECK(p->enqueue(std::make_shared<const mdp::buffer>(100), 10, id) == mdp::mdp_peer::enqueue_result::path_refused);
    CHECK_EQ(id, mdp::msg_id{ 0 });
    CHECK(!p->holds_unsent());
}

// The instance sealed its records between the check in send() and the enqueue: the message is refused, not queued behind
// the last look of a stop.
static void no_message_is_queued_after_the_seal()
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    mdp::msg_id id = 0;
    CHECK(p->enqueue(std::make_shared<const mdp::buffer>(100), 10, id) == mdp::mdp_peer::enqueue_result::ok);
    p->seal();
    mdp::msg_id late = 0;
    CHECK(p->enqueue(std::make_shared<const mdp::buffer>(100), 10, late) == mdp::mdp_peer::enqueue_result::sealed);
    CHECK_EQ(late, mdp::msg_id{ 0 });
    CHECK(p->holds_unsent()); // the one taken before the seal
    CHECK(p->state_of(id) == mdp::message_status::queued);
    CHECK(p->state_of(id + 1) == mdp::message_status::unknown);
}

static void queued_message_keeps_the_record()
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    mdp::msg_id id = 0;
    CHECK(p->enqueue(std::make_shared<const mdp::buffer>(100), 10, id) == mdp::mdp_peer::enqueue_result::ok);
    CHECK(!p->evict_if_idle(std::chrono::steady_clock::now() + 1h, 1s));
}

// The eviction check has found the record unpinned and waits for its mutex, whose holder pins (or blacklists) it.
template<class F>
static void marked_while_the_check_waits(F mark)
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    std::unique_lock<std::mutex> lock(p->mtx);
    auto evicted = std::async(std::launch::async, [&] { return p->evict_if_idle(std::chrono::steady_clock::now() + 1h, 1s); });
    std::this_thread::sleep_for(200ms); // for the check to reach the mutex; had it not, it would see the mark at once
    mark(*p);
    lock.unlock();
    CHECK(!evicted.get());
    CHECK(!p->evicted);
}

// The waits of the transmissions of one message, summed one by one.
static std::chrono::milliseconds summed(const mdp::config& cfg)
{
    std::chrono::milliseconds total{ 0 };
    for (uint32_t k = 0; k <= cfg.retransmission_retry_limit; k++) {
        total += mdp::backoff(cfg.packet_retransmission_timeout, k, cfg.max_backoff_doublings);
    }
    return total;
}

static void held_as_long_as_the_retransmissions_take()
{
    mdp::config cfg;
    for (uint32_t doublings : { 0u, 3u, 16u, 6u }) {
        cfg.max_backoff_doublings = doublings;
        for (uint32_t limit : { 0u, 1u, 5u, 6u, 7u, 10u, 1000u, 100000u }) {
            cfg.retransmission_retry_limit = limit;
            CHECK(idle_record(cfg)->hold_limit == summed(cfg));
        }
    }
    // The table of the documentation: the defaults give a silent peer up after 76.6 s, 2.2 s without doubling.
    cfg = {};
    CHECK(idle_record(cfg)->hold_limit == 76600ms);
    cfg.max_backoff_doublings = 0;
    CHECK(idle_record(cfg)->hold_limit == 2200ms);
    cfg.max_backoff_doublings = 3;
    CHECK(idle_record(cfg)->hold_limit == 14200ms);
    cfg.max_backoff_doublings = 16;
    CHECK(idle_record(cfg)->hold_limit == 409400ms);
    cfg.max_backoff_doublings = 6;
    // The largest limit: 2^32 waits, the first six of 1, 2, 4 ... 32 times the base, the rest of 64 times.
    cfg.retransmission_retry_limit = std::numeric_limits<uint32_t>::max();
    cfg.packet_retransmission_timeout = 1ms;
    CHECK(idle_record(cfg)->hold_limit == std::chrono::milliseconds((int64_t{ 1 } << 38) - 321));
    // A sum beyond what a time point can take stays below it.
    cfg.packet_retransmission_timeout = 200ms;
    const auto held = idle_record(cfg)->hold_limit;
    CHECK(held > std::chrono::hours(24 * 365 * 100));
    CHECK(std::chrono::steady_clock::now() + held > std::chrono::steady_clock::now());
}

int main()
{
    held_as_long_as_the_retransmissions_take();
    evicted_record_takes_no_message();
    queued_message_keeps_the_record();
    no_message_is_queued_after_the_path_was_refused();
    no_message_is_queued_after_the_seal();
    marked_while_the_check_waits([](mdp::mdp_peer& p) { p.pinned = true; });
    marked_while_the_check_waits([](mdp::mdp_peer& p) { p.blacklisted = true; });
    return CHECK_RESULT();
}
