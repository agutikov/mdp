#pragma once

// Who wakes whom: the engine, asleep for lack of work, and an application thread, asleep in receive() or poll_events().

#include "mdp/config.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace mdp {

// One turn of a spinning wait: gives the processor to a thread that waits for it, and returns at once when none does. A
// spin that only paused would hold off the very thread it waits for whenever there are more threads than processors.
inline void spin_yield()
{
    std::this_thread::yield();
}

// How the engine sleeps. Whoever publishes work for it (send(), a call that changed protocol state, a receive() that
// released held confirmations, stop) calls notify() after publishing it. The sleep is left at once by a notification,
// by a datagram on the socket it was given, and after `max_wait` at the latest, so every deadline is met as late as the
// length of the sleep.
//
// `pending_` says that work was published since the engine last looked; it is cleared at the top of every round,
// before the queues are read. `asleep_` says that the engine is in the sleep or entering it. A notifier publishes,
// then sets `pending_`, then reads `asleep_`; the engine sets `asleep_`, then reads `pending_`; all sequentially
// consistent, so either the notifier sees `asleep_` or the engine sees `pending_`. A notifier that finds `pending_`
// set does nothing more: the engine has not looked since and will see its work too, so a busy engine, and one that was
// notified and has not yet run, are not notified again.
class engine_wake
{
public:
    engine_wake(); // an event descriptor; throws std::system_error when there is none to be had
    ~engine_wake();
    engine_wake(const engine_wake&) = delete;
    engine_wake& operator=(const engine_wake&) = delete;
    engine_wake(engine_wake&&) = delete;
    engine_wake& operator=(engine_wake&&) = delete;

    // For any thread: the work is published; makes the engine's next round (or its sleep) start now.
    void notify() const
    {
        if (pending_.exchange(true, std::memory_order_seq_cst)) {
            return;
        }
        if (asleep_.load(std::memory_order_seq_cst)) {
            signal();
        }
    }

    // For any thread, when the instance stops: the same, also when `pending_` is already set (the engine may be about
    // to clear it after the flag it must see was stored).
    void notify_stop() const
    {
        pending_.store(true, std::memory_order_seq_cst);
        if (asleep_.load(std::memory_order_seq_cst)) {
            signal();
        }
    }

    // The engine, at the top of a round: what is published after this is for the next round.
    void begin_round() { pending_.exchange(false, std::memory_order_seq_cst); }

    // The engine: whether work was published since the last begin_round().
    [[nodiscard]] bool pending() const { return pending_.load(std::memory_order_acquire); }

    // The engine, with nothing to do: sleeps until a notification, a datagram on `socket` (-1: none is looked at), or
    // `max_wait`. The sleep is not entered when work was published since the round began, or `stop` is set.
    void wait(std::chrono::nanoseconds max_wait, const std::atomic<bool>& stop, int socket = -1);

    // The engine: sleeps `pause`, or until a datagram on `socket`; takes no notification.
    static void pause(std::chrono::nanoseconds pause, int socket);

private:
    void signal() const;

    const int event_;
    // Mutable: a notification is a call on the instance that a const caller (send() takes a const instance) may make.
    mutable std::atomic<bool> pending_{ false };
    mutable std::atomic<bool> asleep_{ false };
};

// How application threads sleep until a queue of the instance has something. A consumer holds `mutex`, the lock of the
// consumers' side of that queue, and calls wait_for(); the producer publishes without any lock and calls notify().
//
// The consumer counts itself, then looks at the queue; the producer publishes, then reads the count by a read-modify-write
// of the same variable: either it sees the consumer, or the consumer's count comes after it and so does its look at the
// queue.
class sleepers
{
public:
    std::mutex mutex; // NOLINT(misc-non-private-member-variables-in-classes): the consumers take it to take from the queue

    // The caller holds `mutex` through `lock`.
    template<class Ready>
    void wait_for(std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds timeout, Ready ready)
    {
        count_.fetch_add(1, std::memory_order_seq_cst);
        cv_.wait_for(lock, timeout, ready);
        count_.fetch_sub(1, std::memory_order_seq_cst);
    }

    // The producer, after publishing: wakes the consumers that sleep.
    void notify()
    {
        if (count_.fetch_add(0, std::memory_order_seq_cst) == 0) {
            return;
        }
        notify_all();
    }

    // The same without the look at the count, for a stop: the lock is taken and released between the caller's store of
    // what the consumers wait for and the notification, so that a consumer either sees it or is already waiting.
    void notify_all()
    {
        {
            std::scoped_lock lock(mutex);
        }
        cv_.notify_all();
    }

private:
    std::atomic<uint32_t> count_{ 0 };
    std::condition_variable cv_;
};

// Waits for `ready` the way config::engine_idle says: spinning for config::engine_spin (or all of `timeout`, or not at
// all), then asleep. `lock` holds the consumers' mutex of `gate` afterwards.
template<class Ready>
void wait_for_work(const config& cfg,
                   sleepers& gate,
                   std::unique_lock<std::mutex>& lock,
                   std::chrono::milliseconds timeout,
                   Ready ready)
{
    if (timeout.count() <= 0) {
        lock.lock();
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    if (cfg.engine_idle != engine_idle_policy::sleep) {
        const auto spin = cfg.engine_idle == engine_idle_policy::spin
                              ? std::chrono::nanoseconds(timeout)
                              : std::min<std::chrono::nanoseconds>(cfg.engine_spin, timeout);
        while (!ready() && std::chrono::steady_clock::now() - start < spin) {
            spin_yield();
        }
    }
    lock.lock();
    const std::chrono::nanoseconds left = std::chrono::nanoseconds(timeout) - (std::chrono::steady_clock::now() - start);
    if (!ready() && left.count() > 0) {
        gate.wait_for(lock, left, ready);
    }
}

} // namespace mdp
