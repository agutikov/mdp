// The meson option allocator: a program built against the library gets malloc, free and operator new of the allocator it
// names (MDP_ALLOCATOR_NAME, the library's name without `lib`), and the library delivers with it.

#include "check.h"

#include "mdp/context.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <string>
#include <vector>

#ifndef MDP_ALLOCATOR_NAME
#define MDP_ALLOCATOR_NAME "libc" // for tools that read this file outside a build with the option
#endif

using namespace std::chrono_literals;

int main()
{
    // The object that defines the `malloc` the program's calls go to.
    Dl_info info{};
    void* symbol = ::dlsym(RTLD_DEFAULT, "malloc");
    CHECK(symbol != nullptr);
    CHECK(::dladdr(symbol, &info) != 0);
    const std::string object = info.dli_fname != nullptr ? info.dli_fname : "";
    std::printf("malloc is in %s\n", object.c_str());
    CHECK(object.contains(MDP_ALLOCATOR_NAME));

    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log.level = mdp::parse_log_level("error");
    mdp::context a(cfg);
    mdp::context b(cfg);
    a.start();
    b.start();
    const auto peer = a.connect(b.local_endpoint());
    mdp::buffer payload(100'000);
    std::ranges::fill(payload.span(), std::byte{ 7 });
    CHECK(a.send(peer, payload.cspan()).status == mdp::send_status::ok);
    std::vector<mdp::received_message> got;
    b.receive(got, 1, 10s);
    CHECK_EQ(got.size(), 1u);
    CHECK(!got.empty() && got.front().payload.size() == payload.size());
    a.stop();
    b.stop();
    return CHECK_RESULT();
}
