// F-065 witness driver: connect() of a context whose retransmission_retry_limit is the largest value the key accepts,
// and of one with a large ordinary value for comparison.
#include "mdp/context.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

using namespace std::chrono_literals;

static bool connects(const char* limit)
{
    mdp::config c = mdp::config::from_string(std::string("listen=127.0.0.1:0\nretransmission_retry_limit=") + limit);
    c.log.level = spdlog::level::off;
    // Never destroyed: the thread inside connect() cannot be stopped.
    auto* ctx = new mdp::context(c);
    auto* done = new std::atomic<bool>(false);
    std::thread([ctx, done] {
        ctx->connect(mdp::resolve("127.0.0.1", "9"));
        *done = true;
    }).detach();
    for (int i = 0; i < 2000 && !*done; i++) {
        std::this_thread::sleep_for(10ms);
    }
    return *done;
}

int main()
{
    bool all = true;
    for (const char* limit : { "1000000", "4294967295" }) {
        const bool returned = connects(limit);
        std::printf("retransmission_retry_limit=%s: accepted; connect() %s\n",
                    limit,
                    returned ? "returned" : "did not return within 20 s");
        std::fflush(stdout);
        all = all && returned;
    }
    std::_Exit(all ? 0 : 1);
}
