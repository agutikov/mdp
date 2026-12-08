// send() against a stop: a send() that has passed its test of "stopping" and is held before it queues its message (in
// the allocation of the copy that a message larger than a datagram gets, which this executable's operator new[] holds)
// while the context runs its whole stop sequence, or stops at once, is refused. Were the message queued then, it would be
// accepted, never sent and without an outcome after stop() had returned.
#include "check.h"

#include "mdp/context.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr size_t marked = 1777; // the size of the payload whose copy is held: more than a block, so it is allocated
thread_local bool hold_this_thread = false;
std::atomic<bool> held{ false };
std::atomic<bool> release{ false };

} // namespace

void* operator new[](std::size_t n)
{
    if (hold_this_thread && n == marked) {
        held = true;
        while (!release) {
            std::this_thread::sleep_for(1ms);
        }
    }
    if (void* p = std::malloc(n)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete[](void* p) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}

static mdp::config node()
{
    mdp::config c = mdp::config::from_string("log_level=off");
    c.listen = mdp::resolve("127.0.0.1", "0");
    return c;
}

static void held_over_the_stop(std::chrono::milliseconds budget)
{
    held = false;
    release = false;
    mdp::context b(node());
    mdp::context a(node());
    b.start();
    a.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    const std::array<std::byte, 100> first{};
    CHECK(a.send(to_b, first).status == mdp::send_status::ok);

    mdp::sent_message late;
    std::thread sender([&] {
        hold_this_thread = true;
        const std::array<std::byte, marked> payload{};
        late = a.send(to_b, payload);
    });
    while (!held) {
        std::this_thread::sleep_for(1ms);
    }
    const bool clean = a.stop(budget);
    release = true;
    sender.join();

    CHECK(late.status == mdp::send_status::stopped);
    CHECK_EQ(late.id, mdp::msg_id{ 0 });
    if (budget.count() > 0) {
        CHECK(clean);
        std::vector<mdp::event> events;
        a.poll_events(events, 16);
        CHECK_EQ(events.size(), size_t{ 1 }); // the first message, and nothing else
    }
}

int main()
{
    held_over_the_stop(10s);
    held_over_the_stop(0ms);
    return CHECK_RESULT();
}
