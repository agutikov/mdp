#pragma once

// The engine: the one thread of an instance that owns its socket and its protocol state (docs/architecture/threads.md).

#include "mdp/context.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

namespace mdp {

// The lock of the protocol state. The engine holds it while it works, not while it receives or waits. A call that needs
// that state (statistics, reset_peer(), a refusal, stop()) takes it with `visit`; the engine lets those who wait in
// before it takes the lock again, so that a busy engine does not keep them out.
class engine_lock
{
public:
    // The engine.
    void lock()
    {
        while (waiting_.load(std::memory_order_acquire) != 0) {
            std::this_thread::yield();
        }
        mutex_.lock();
        owner_.store(std::this_thread::get_id(), std::memory_order_relaxed);
    }
    void unlock()
    {
        owner_.store(std::thread::id{}, std::memory_order_relaxed);
        mutex_.unlock();
    }

    // Whether the calling thread holds it (only that thread ever stores its own id).
    [[nodiscard]] bool held_here() const { return owner_.load(std::memory_order_relaxed) == std::this_thread::get_id(); }

    // Any other thread, for the time of a call. In a thread that holds the lock already (a log sink or a packet filter
    // that calls into its instance from the engine) it takes nothing.
    class visit
    {
    public:
        explicit visit(engine_lock& lock) : lock_(lock.held_here() ? nullptr : &lock)
        {
            if (lock_ != nullptr) {
                lock_->waiting_.fetch_add(1, std::memory_order_acq_rel);
                lock_->mutex_.lock();
                lock_->owner_.store(std::this_thread::get_id(), std::memory_order_relaxed);
                lock_->waiting_.fetch_sub(1, std::memory_order_acq_rel);
            }
        }
        ~visit()
        {
            if (lock_ != nullptr) {
                lock_->unlock();
            }
        }
        visit(const visit&) = delete;
        visit& operator=(const visit&) = delete;
        visit(visit&&) = delete;
        visit& operator=(visit&&) = delete;

    private:
        engine_lock* lock_;
    };

    // Runs `call`, a callback of the application, with the lock let go.
    template<class Call>
    void outside(Call call)
    {
        if (!held_here()) {
            call();
            return;
        }
        unlock();
        call();
        lock();
    }

private:
    std::mutex mutex_;
    std::atomic<std::thread::id> owner_{};
    std::atomic<uint32_t> waiting_{ 0 };
};

void engine_loop(context::impl& inst);

} // namespace mdp
