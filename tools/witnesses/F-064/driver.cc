// F-064 witness driver: the first pinning of the receiver thread fails (the executable defines
// pthread_setaffinity_np(), which the library calls, and fails once), start() throws, and start() is called again.
#include "mdp/context.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <exception>
#include <pthread.h>
#include <span>
#include <string>
#include <vector>

using namespace std::chrono_literals;

static int pin_failures = 1;
extern "C" int pthread_setaffinity_np(pthread_t, size_t, const cpu_set_t*) noexcept
{
    return pin_failures-- > 0 ? EINVAL : 0;
}

static mdp::config base(int cpu)
{
    mdp::config c = mdp::config::from_string("listen=127.0.0.1:0");
    c.log.level = spdlog::level::off;
    c.receiver_cpu = cpu;
    return c;
}

int main()
{
    mdp::context b(base(-1));
    b.start();
    mdp::context a(base(0));
    for (int n = 1; n <= 2; n++) {
        try {
            a.start();
            std::printf("start() %d: returned\n", n);
        } catch (const std::exception&) {
            std::printf("start() %d: threw\n", n);
        }
    }
    const auto peer = a.connect(b.local_endpoint());
    const std::string text(100, 'x');
    const auto sent = a.send(peer, std::as_bytes(std::span(text)));
    std::vector<mdp::received_message> in;
    const size_t got = b.receive(in, 1, 3s);
    std::printf("send(): %s; received by the peer within 3 s: %zu; failed(): %s\n",
                mdp::to_string(sent.status),
                got,
                a.failed() ? "true" : "false");
    return got == 1 ? 0 : 1;
}
