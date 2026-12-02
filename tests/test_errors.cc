// Fatal syscall errors are reported to the owner of the instance, never by
// ending the process. The failures are injected by defining sendmmsg() and
// recvmmsg() in this executable, which take precedence over libc's for the
// library as well (the executable exports them).
#include "check.h"

#include "load_generator.h"
#include "mdp/context.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <dlfcn.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

static std::atomic<bool> fail_send{ false };
static std::atomic<bool> fail_recv{ false };

extern "C" int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    if (fail_send.load()) {
        errno = EBADF;
        return -1;
    }
    static auto real = reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int)>(dlsym(RTLD_NEXT, "sendmmsg"));
    return real(fd, msgs, vlen, flags);
}

extern "C" int recvmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags, struct timespec* to)
{
    if (fail_recv.load()) {
        errno = EBADF;
        return -1;
    }
    static auto real =
        reinterpret_cast<int (*)(int, struct mmsghdr*, unsigned, int, struct timespec*)>(dlsym(RTLD_NEXT, "recvmmsg"));
    return real(fd, msgs, vlen, flags, to);
}

template<class F>
static bool wait_for(F pred)
{
    auto end = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return pred();
}

static void expect_failure(std::atomic<bool>& flag, mdp::error_code code, bool with_load)
{
    std::atomic<int> handler_calls{ 0 };
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.on_error = [&](const mdp::error& e) {
        CHECK(e.code == code);
        handler_calls++;
    };
    mdp::context idle_target(cfg);
    mdp::context c(cfg);
    CHECK(!c.failed());
    c.start();
    // sender: needs something to send (load); receiver: fails on its next call
    flag = true;
    if (with_load) {
        std::atomic<bool> never{ false };
        // The send path fails while the load is still being queued.
        generate_load(c, c.connect(idle_target.local_endpoint()), 100, 1024, never);
    }
    if (!with_load) {
        // The receiver thread is blocked inside the real recvmmsg(); a datagram
        // brings it back to the next (failing) call.
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        auto dst = c.local_endpoint();
        char junk[32] = {};
        sendto(fd, junk, sizeof(junk), 0, dst.data(), dst.size());
        close(fd);
    }
    CHECK(wait_for([&] { return c.failed(); }));
    flag = false;

    auto e = c.last_error();
    CHECK(e.has_value());
    if (e) {
        CHECK(e->code == code);
        CHECK(e->sys_errno == EBADF);
        CHECK(!e->message.empty());
    }
    CHECK(wait_for([&] { return handler_calls.load() == 1; }));
    c.stop(); // joins; the process is still alive
    CHECK(handler_calls.load() == 1);
}

int main()
{
    expect_failure(fail_recv, mdp::error_code::receive_failed, false);
    // The sender thread has no packets to send until it has load.
    expect_failure(fail_send, mdp::error_code::send_failed, true);
    // The process is alive and a new instance works after both failures.
    {
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        mdp::context c(cfg);
        c.start();
        CHECK(!c.failed());
    }
    return CHECK_RESULT();
}
