// send() against a stop: a message larger than a datagram is copied (into the memory of the instance) between send()'s
// test of "stopping" and the queueing. A send() that is in that step while the context runs its whole stop sequence is
// refused; were its message queued then, it would be accepted, never sent and without an outcome after stop() had
// returned. A thread sends such messages while another stops the context, at many different moments: every message
// accepted ends with an event, and what is refused after the stop says so.
#include "check.h"

#include "mdp/context.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

constexpr size_t marked = 1777; // more than a block: it is copied

static mdp::config node()
{
    mdp::config c = mdp::config::from_string("log_level=off\nmemory_limit=134217728\nmax_peers=2");
    c.listen = mdp::resolve("127.0.0.1", "0");
    return c;
}

static void sent_over_the_stop(std::chrono::microseconds after, std::chrono::milliseconds budget)
{
    mdp::context b(node());
    mdp::context a(node());
    b.start();
    a.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    std::atomic<uint64_t> accepted{ 0 };
    std::thread sender([&] {
        const std::array<std::byte, marked> payload{};
        for (int i = 0; i < 100000; i++) {
            const mdp::send_status status = a.send(to_b, payload).status;
            if (status == mdp::send_status::ok) {
                accepted++;
            } else if (status != mdp::send_status::queue_full) {
                return;
            }
        }
    });
    // b hands what it receives to its application, so that it confirms (it holds confirmations back while many wait).
    std::atomic<bool> stopping{ false };
    std::thread consumer([&] {
        std::vector<mdp::received_message> in;
        while (!stopping) {
            in.clear();
            b.receive(in, 1024, 5ms);
        }
    });
    std::this_thread::sleep_for(after);
    const bool clean = a.stop(budget);
    stopping = true;
    consumer.join();
    sender.join();
    // After the stop nothing more is taken: this call is refused.
    const std::array<std::byte, marked> payload{};
    CHECK(a.send(to_b, payload).status == mdp::send_status::stopped);
    if (budget.count() > 0) {
        CHECK(clean);
        std::vector<mdp::event> events;
        while (a.poll_events(events, 4096, 0ms) != 0) {
        }
        CHECK_EQ(events.size(), static_cast<size_t>(accepted.load())); // an outcome for every message accepted
    }
}

int main()
{
    for (int i = 0; i < 60; i++) {
        sent_over_the_stop(std::chrono::microseconds(i * 150), 10s);
    }
    for (int i = 0; i < 20; i++) {
        sent_over_the_stop(std::chrono::microseconds(i * 150), 0ms);
    }
    return CHECK_RESULT();
}
