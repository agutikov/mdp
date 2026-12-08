#include "wake.h"

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <sys/eventfd.h>
#include <sys/poll.h>
#include <system_error>
#include <unistd.h>

namespace mdp {

namespace {

constexpr int64_t ns_per_second = 1'000'000'000;

timespec timespec_of(std::chrono::nanoseconds d)
{
    const int64_t ns = d.count() > 0 ? d.count() : 0;
    return { .tv_sec = static_cast<time_t>(ns / ns_per_second), .tv_nsec = static_cast<long>(ns % ns_per_second) };
}

int make_event()
{
    const int fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), "eventfd()");
    }
    return fd;
}

} // namespace

engine_wake::engine_wake() : event_(make_event()) {}

engine_wake::~engine_wake()
{
    ::close(event_);
}

void engine_wake::signal() const
{
    const uint64_t one = 1;
    // It fails only when the count is full, and then the descriptor is readable already.
    [[maybe_unused]] const auto written = ::write(event_, &one, sizeof(one));
}

void engine_wake::wait(std::chrono::nanoseconds max_wait, const std::atomic<bool>& stop, int socket)
{
    asleep_.store(true, std::memory_order_seq_cst);
    if (!pending_.load(std::memory_order_seq_cst) && !stop.load(std::memory_order_seq_cst)) {
        // A negative descriptor is ignored by ppoll().
        std::array<pollfd, 2> fds{
            pollfd{ .fd = event_, .events = POLLIN, .revents = 0 },
            pollfd{ .fd = socket, .events = POLLIN, .revents = 0 },
        };
        const timespec limit = timespec_of(max_wait);
        if (::ppoll(fds.data(), fds.size(), &limit, nullptr) > 0 && fds[0].revents != 0) {
            uint64_t count = 0;
            [[maybe_unused]] const auto taken = ::read(event_, &count, sizeof(count));
        }
    }
    asleep_.store(false, std::memory_order_seq_cst);
}

void engine_wake::pause(std::chrono::nanoseconds pause, int socket)
{
    pollfd fd{ .fd = socket, .events = POLLIN, .revents = 0 };
    const timespec limit = timespec_of(pause);
    ::ppoll(&fd, 1, &limit, nullptr);
}

} // namespace mdp
