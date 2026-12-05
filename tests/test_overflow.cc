// More than max_pending_confirmations unacknowledged confirmations for one peer: the instance
// reports confirmations_overflow to its owner (the process keeps running), and the callback that
// tells it may call into the context.
//
// For the report a raw UDP socket plays a peer that sends distinct data messages and never
// acknowledges the confirmations it gets back.
#include "check.h"

#include "mdp/context.h"
#include "raw_packets.h"
#include "wire.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

// config::on_error asks its own context for the statistics, which locks every peer: the library holds none of those
// locks while it calls. The failure is raised by the receiver thread for the confirmations of one peer.
static void callback_may_ask_the_context()
{
    std::atomic<bool> returned{ false };
    mdp::context* victim = nullptr;
    mdp::config rc;
    rc.listen = mdp::resolve("127.0.0.1", "0");
    rc.max_pending_confirmations = 1;
    rc.on_error = [&](const mdp::error& e) {
        CHECK(e.code == mdp::error_code::confirmations_overflow);
        CHECK(victim->stats_snapshot().peers.size() == 1);
        returned = true;
    };
    mdp::config sc;
    sc.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context sender(sc);
    auto receiver = std::make_unique<mdp::context>(rc);
    victim = receiver.get();
    sender.start();
    receiver->start();
    const auto peer = sender.connect(receiver->local_endpoint());
    const std::string text(100, 'x');
    for (int i = 0; i < 50; i++) {
        sender.send(peer, std::as_bytes(std::span(text)));
    }
    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (!returned && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }
    if (!returned) {
        std::fprintf(stderr, "on_error did not return from a call into its context\n");
        std::_Exit(EXIT_FAILURE); // a receiver thread that locked itself out cannot be joined
    }
}

int main()
{
    callback_may_ask_the_context();
    std::atomic<int> handler_calls{ 0 };
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.max_pending_confirmations = 50'000;
    cfg.on_error = [&](const mdp::error& e) {
        CHECK(e.code == mdp::error_code::confirmations_overflow);
        handler_calls++;
    };
    mdp::context c(cfg);
    c.start();
    // The application takes everything it gets, so the delivery queue never fills.
    std::atomic<bool> done{ false };
    std::thread consumer([&] {
        std::vector<mdp::received_message> in;
        while (!done) {
            in.clear();
            c.receive(in, 4096, 20ms);
        }
    });

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(fd >= 0);
    auto dst = c.local_endpoint();

    // Data message: 20-byte header (flags_and_id, size, block, crc) and a 1-byte payload.
    constexpr int BATCH = 200;
    std::vector<mmsghdr> msgs(BATCH);
    std::vector<iovec> iov(2 * BATCH);
    std::byte payload{ 0 };
    mdp::buffer hdr(BATCH * mdp::wire::header_size);
    for (int i = 0; i < BATCH; i++) {
        iov[2 * i] = { hdr.data() + i * mdp::wire::header_size, mdp::wire::header_size };
        iov[2 * i + 1] = { &payload, 1 };
        memset(&msgs[i], 0, sizeof(mmsghdr));
        msgs[i].msg_hdr.msg_iov = &iov[2 * i];
        msgs[i].msg_hdr.msg_iovlen = 2;
        msgs[i].msg_hdr.msg_name = (void*)dst.data();
        msgs[i].msg_hdr.msg_namelen = dst.size();
    }

    uint64_t next_id = 1;
    uint64_t total = 0;
    auto deadline = std::chrono::steady_clock::now() + 280s;
    while (!c.failed() && std::chrono::steady_clock::now() < deadline) {
        for (int i = 0; i < BATCH; i++) {
            mdp::wire::header h;
            h.id = next_id++;
            h.size = 1;
            std::span<std::byte, mdp::wire::header_size> hb(hdr.data() + i * mdp::wire::header_size, mdp::wire::header_size);
            mdp::wire::encode_header(h, hb);
            mdp::wire::seal(hb, std::span<const std::byte>(&payload, 1), true);
        }
        int r = sendmmsg(fd, msgs.data(), BATCH, 0);
        if (r > 0) {
            total += r;
        }
        // Keep the receiver's socket buffer from overflowing.
        auto t0 = std::chrono::steady_clock::now();
        while (c.stats_snapshot().counters.rx_data_packets + 20 < total && std::chrono::steady_clock::now() - t0 < 5ms) {
            std::this_thread::yield();
        }
    }
    close(fd);

    CHECK(c.failed());
    done = true;
    consumer.join();
    auto e = c.last_error();
    CHECK(e.has_value());
    if (e) {
        CHECK(e->code == mdp::error_code::confirmations_overflow);
        CHECK(e->sys_errno == 0);
    }
    c.stop();
    CHECK(handler_calls.load() == 1);
    return CHECK_RESULT();
}
