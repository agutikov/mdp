// The send thread's wait (sender_wake): a notification ends the wait, whenever it comes relative to it, and a notifier
// that finds work already announced does nothing more. The waits here are an hour long, so a notification that is lost
// makes the test hang to its timeout: no verdict reads a clock.
#include "check.h"

#include "sender.h"

#include <atomic>
#include <chrono>
#include <cstdint>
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
    wake.wait(forever, stop, std::chrono::nanoseconds{ 0 });
    // The send thread clears the announcement at the top of its round: the next wait is a real one again.
    wake.begin_round();
    wake.notify();
    wake.wait(forever, stop, std::chrono::nanoseconds{ 0 });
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
    wake.wait(forever, stop, std::chrono::nanoseconds{ 0 });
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
    wake.wait(forever, stop, std::chrono::nanoseconds{ 0 });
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
                to_b.wait(forever, stop, std::chrono::nanoseconds{ 0 });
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
            to_a.wait(forever, stop, std::chrono::nanoseconds{ 0 });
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
            wake.wait(forever, stop, std::chrono::nanoseconds{ 0 });
            continue;
        }
        taken = now;
    }
    for (auto& t : notifiers) {
        t.join();
    }
    CHECK_EQ(taken, per_thread * threads);
}

} // namespace

// The numbers that docs/architecture/threads.md names.
static_assert(sender_state::max_idle_wait == std::chrono::milliseconds{ 1 });
static_assert(sender_state::gather_pause == std::chrono::microseconds{ 200 });
static_assert(sender_state::gather_interval == std::chrono::microseconds{ 10 });
static_assert(sender_state::gather_min_datagrams == 2);

int main()
{
    notified_before_the_wait();
    notified_during_the_wait();
    stopped();
    ping_pong();
    many_notifiers();
    return CHECK_RESULT();
}
