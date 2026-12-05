// Idle eviction against work that arrives while it happens: a record that is evicted accepts no message, and one
// that was pinned or blacklisted before the sender thread could mark it is not evicted.
//
// The peer record is driven directly, the interleaving of the two threads laid out by hand.
#include "check.h"

#include "mdp/context.h"
#include "peer.h"

#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

using namespace std::chrono_literals;

static std::shared_ptr<mdp_peer> idle_record(const mdp::config& cfg)
{
    return std::make_shared<mdp_peer>(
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
    CHECK(p->enqueue(payload, 10, 10, id) == mdp_peer::enqueue_result::evicted);
    CHECK_EQ(id, mdp::msg_id{ 0 });
    CHECK(p->out_queue.empty());
}

static void queued_message_keeps_the_record()
{
    const mdp::config cfg;
    auto p = idle_record(cfg);
    mdp::msg_id id = 0;
    CHECK(p->enqueue(std::make_shared<const mdp::buffer>(100), 10, 10, id) == mdp_peer::enqueue_result::ok);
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

int main()
{
    evicted_record_takes_no_message();
    queued_message_keeps_the_record();
    marked_while_the_check_waits([](mdp_peer& p) { p.pinned = true; });
    marked_while_the_check_waits([](mdp_peer& p) { p.blacklisted = true; });
    return CHECK_RESULT();
}
