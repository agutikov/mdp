// Boilerplate, written once for every example: stopping on a signal, the line that says where a program listens, and the
// one place where an exception ends a program.
#pragma once

#include "mdp/config.h"
#include "mdp/context.h"

#include <csignal>
#include <cstdio>
#include <exception>
#include <string>

namespace example {

namespace detail {
inline volatile std::sig_atomic_t interrupted_flag = 0;
inline void on_signal(int /*signal*/)
{
    interrupted_flag = 1;
}
} // namespace detail

// From now on SIGINT and SIGTERM do not kill the program: interrupted() says they came, and the program leaves its loop.
inline void stop_on_signals()
{
    std::signal(SIGINT, detail::on_signal);
    std::signal(SIGTERM, detail::on_signal);
}

inline bool interrupted()
{
    return detail::interrupted_flag != 0;
}

// "WHAT on ADDRESS": the line the test scripts wait for to learn the port of a program that listens on port 0.
inline void announce(const std::string& what, mdp::context& ctx, const std::string& more = {})
{
    std::printf("%s on %s%s\n", what.c_str(), mdp::to_string(ctx.local_endpoint()).c_str(), more.c_str());
    std::fflush(stdout);
}

// Runs `body`, which returns the exit status; an exception ends the program with 1 and a line on standard error. `mtu_hint`
// is added to the line when the library says its MTU is too small for the block size.
template<typename Body>
int run(const char* program, Body&& body, const char* mtu_hint = "")
{
    try {
        return body();
    } catch (const mdp::mtu_error& e) {
        std::fprintf(stderr, "%s: %s\n%s", program, e.what(), *mtu_hint != '\0' ? (std::string(mtu_hint) + "\n").c_str() : "");
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", program, e.what());
        return 1;
    }
}

} // namespace example
