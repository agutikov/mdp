// start()/stop() semantics and a start/stop soak (run under ASan for leaks).
#include "check.h"

#include "mdp/context.h"

#include <cstdlib>
#include <stdexcept>

static mdp::config loopback_config()
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

int main()
{
    // Never started: destructor and stop() are fine.
    {
        mdp::context c(loopback_config());
        c.stop();
        c.stop();
    }
    {
        mdp::context c(loopback_config());
    }

    // Stop is idempotent; start() twice or after stop() is refused.
    {
        mdp::context c(loopback_config());
        c.start();
        bool threw = false;
        try {
            c.start();
        } catch (const std::logic_error&) {
            threw = true;
        }
        CHECK(threw);
        c.stop();
        c.stop();
        threw = false;
        try {
            c.start();
        } catch (const std::logic_error&) {
            threw = true;
        }
        CHECK(threw);
        CHECK(!c.failed());
    }

    // Soak: construct, start, stop 1000 times (destructor stops).
    const char* n = std::getenv("MDP_SOAK_ITERATIONS");
    int iterations = n ? std::atoi(n) : 1000;
    for (int i = 0; i < iterations; i++) {
        mdp::context c(loopback_config());
        c.start();
        if (i % 2 == 0) {
            c.stop();
        }
    }

    return CHECK_RESULT();
}
