// The send thread's wait (sender_wake): a notification ends the wait, whenever it comes relative to it, and a notifier
// that finds work already announced does nothing more. The waits here are an hour long, so a notification that is lost
// makes the test hang to its timeout: no verdict reads a clock.
#include "check.h"

#include "mdp/config.h"
#include "sender.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

using namespace mdp;

namespace {

constexpr std::chrono::hours forever{ 1 };

// A notification published before the wait: the wait returns at once (the round that found nothing was not told).
void notified_before_the_wait()
{
    sender_wake wake;
    const std::atomic<bool> stop{ false };
    wake.notify();
    wake.wait(forever, stop);
    // The send thread clears the announcement at the top of its round: the next wait is a real one again.
    wake.begin_round();
    wake.notify();
    wake.wait(forever, stop);
}

// A notification during the wait ends it.
void notified_during_the_wait()
{
    sender_wake wake;
    const std::atomic<bool> stop{ false };
    std::atomic<bool> waiting{ false };
    std::thread notifier([&] {
        while (!waiting.load()) {
            std::this_thread::yield();
        }
        wake.notify();
    });
    waiting.store(true);
    wake.wait(forever, stop);
    notifier.join();
}

// The stop flag ends the wait, also when `pending` was set before the flag and has not been cleared since (the case that
// notify() alone would not wake).
void stopped()
{
    sender_wake wake;
    std::atomic<bool> stop{ false };
    wake.notify();
    wake.begin_round();
    wake.notify(); // set again, no one to call
    std::thread stopper([&] {
        stop.store(true);
        wake.notify_stop();
    });
    wake.begin_round();
    wake.wait(forever, stop);
    stopper.join();
    CHECK(stop.load());
}

// Two threads wake each other 200 000 times each, through two waits of an hour. Each round of the "send" side clears the
// announcement first, as the send thread does, and the "work" is a counter that the notifier publishes before it calls.
void ping_pong()
{
    constexpr uint64_t rounds = 200'000;
    sender_wake to_a;
    sender_wake to_b;
    const std::atomic<bool> stop{ false };
    std::atomic<uint64_t> a_work{ 0 };
    std::atomic<uint64_t> b_work{ 0 };
    uint64_t a_done = 0;
    uint64_t b_done = 0;
    std::thread b([&] {
        while (b_done < rounds) {
            to_b.begin_round();
            const uint64_t seen = b_work.load();
            if (seen == b_done) {
                to_b.wait(forever, stop);
                continue;
            }
            b_done = seen;
            a_work.fetch_add(1);
            to_a.notify();
        }
    });
    b_work.store(1);
    to_b.notify();
    while (a_done < rounds) {
        to_a.begin_round();
        const uint64_t seen = a_work.load();
        if (seen == a_done) {
            to_a.wait(forever, stop);
            continue;
        }
        a_done = seen;
        if (a_done < rounds) {
            b_work.fetch_add(1);
            to_b.notify();
        }
    }
    b.join();
    CHECK_EQ(a_done, rounds);
    CHECK_EQ(b_done, rounds);
}

// Many notifiers, one waiter: every published item is seen (nothing is left behind a wait).
void many_notifiers()
{
    constexpr uint64_t per_thread = 50'000;
    constexpr int threads = 4;
    sender_wake wake;
    const std::atomic<bool> stop{ false };
    std::atomic<uint64_t> published{ 0 };
    uint64_t taken = 0;
    std::vector<std::thread> notifiers;
    for (int i = 0; i < threads; i++) {
        notifiers.emplace_back([&] {
            for (uint64_t k = 0; k < per_thread; k++) {
                published.fetch_add(1);
                wake.notify();
            }
        });
    }
    while (taken < per_thread * threads) {
        wake.begin_round();
        const uint64_t now = published.load();
        if (now == taken) {
            wake.wait(forever, stop);
            continue;
        }
        taken = now;
    }
    for (auto& t : notifiers) {
        t.join();
    }
    CHECK_EQ(taken, per_thread * threads);
}

// When the send thread pauses before a wait, per policy (config::send_wait), as computed examples: a load (24 datagrams
// in the 150 us since the last wait, which lasted 8 us), one request open (2 in 35 us, a wait of 30 us) and an idle
// instance (nothing in a millisecond, a wait of a millisecond).
void pauses_by_policy()
{
    using std::chrono::microseconds;
    struct want
    {
        send_wait_policy policy;
        const char* interval;
        bool load;
        bool one_open;
        bool idle;
    };
    const want table[] = {
        { send_wait_policy::gather_by_rate, "10us", true, false, false },
        { send_wait_policy::no_gather, "10us", false, false, false },
        { send_wait_policy::gather_after_short_wait, "50us", true, true, false },
        { send_wait_policy::gather_after_round, "10us", true, true, false },
        { send_wait_policy::fixed_sleep, "10us", false, false, false },
    };
    for (const want& w : table) {
        config cfg = config::from_string(std::string("send_wait_interval=") + w.interval);
        cfg.send_wait = w.policy;
        CHECK_EQ(sender_gathers(cfg, 24, microseconds{ 150 }, microseconds{ 8 }), w.load);
        CHECK_EQ(sender_gathers(cfg, 2, microseconds{ 35 }, microseconds{ 30 }), w.one_open);
        CHECK_EQ(sender_gathers(cfg, 0, microseconds{ 1000 }, microseconds{ 1000 }), w.idle);
    }
    // The fewest datagrams that make a load, and the edge of the rate: 2 datagrams in 20 us are one per 10 us, not faster.
    config cfg;
    CHECK(!sender_gathers(cfg, 1, microseconds{ 1 }, microseconds{ 1 }));
    CHECK(sender_gathers(cfg, 2, microseconds{ 19 }, microseconds{ 1 }));
    CHECK(!sender_gathers(cfg, 2, microseconds{ 20 }, microseconds{ 1 }));
    cfg.send_wait_min_datagrams = 3;
    CHECK(!sender_gathers(cfg, 2, microseconds{ 1 }, microseconds{ 1 }));
}

} // namespace

// The number that docs/architecture/threads.md names (the pause, the interval and the fewest datagrams are configuration
// keys, see docs/config-keys.md).
static_assert(sender_state::max_idle_wait == std::chrono::milliseconds{ 1 });

int main()
{
    notified_before_the_wait();
    notified_during_the_wait();
    stopped();
    ping_pong();
    many_notifiers();
    pauses_by_policy();
    return CHECK_RESULT();
}
