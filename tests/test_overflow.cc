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
// locks while it calls. The failure is raised by the engine for the confirmations of one peer.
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
        std::_Exit(EXIT_FAILURE); // an engine that locked itself out cannot be joined
    }
}

// A raw socket plays a peer that sends distinct data messages (ids 1, 2, ...) and never acknowledges what it gets back:
// until the context fails, or `most` messages (0: no limit). Returns how many were sent.
static uint64_t send_distinct(mdp::context& c, uint64_t most)
{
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
    while (!c.failed() && (most == 0 || total < most) && std::chrono::steady_clock::now() < deadline) {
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
    return total;
}

// A sender does not send an id more above its watermark than the receiver's window holds, so a datagram that is lost for a
// while never has the ones after it dropped: the first message is held back until the sender has stopped sending for a
// while (its counter of data datagrams has stood still), then let through; every message arrives and none is dropped for
// its id.
static void a_sender_stays_within_the_span_of_the_receiver()
{
    mdp::config rc;
    rc.listen = mdp::resolve("127.0.0.1", "0");
    mdp::context receiver(rc);
    const uint64_t span = receiver.stats_snapshot().memory.span;
    std::atomic<bool> hold{ true };
    mdp::config sc;
    sc.listen = mdp::resolve("127.0.0.1", "0");
    sc.filter = [&](mdp::filter_direction direction, const mdp::endpoint&, std::span<const std::byte> datagram) {
        mdp::filter_verdict v;
        v.drop = hold && direction == mdp::filter_direction::tx && datagram.size() > mdp::wire::header_size &&
                 datagram[mdp::wire::header_size] == std::byte{ 'X' };
        return v;
    };
    mdp::context sender(sc);
    receiver.start();
    sender.start();
    std::atomic<bool> done{ false };
    std::atomic<uint64_t> got{ 0 };
    std::thread eater([&] {
        std::vector<mdp::received_message> in;
        while (!done) {
            in.clear();
            receiver.receive(in, 4096, 20ms);
            got += in.size();
        }
    });
    const auto peer = sender.connect(receiver.local_endpoint());
    const uint64_t total = 4 * span;
    const std::string first(100, 'X');
    const std::string rest(100, 'a');
    uint64_t queued = 0;
    uint64_t last_sent = 0;
    auto last_change = std::chrono::steady_clock::now();
    const auto deadline = std::chrono::steady_clock::now() + 120s;
    while (queued < total && std::chrono::steady_clock::now() < deadline) {
        const std::string& text = queued == 0 ? first : rest;
        if (sender.send(peer, std::as_bytes(std::span(text))).status == mdp::send_status::ok) {
            queued++;
        } else {
            std::this_thread::sleep_for(1ms);
        }
        const uint64_t sent = sender.stats_snapshot().counters.tx_data_packets;
        if (sent != last_sent) {
            last_sent = sent;
            last_change = std::chrono::steady_clock::now();
        } else if (hold && sent > span / 2 && std::chrono::steady_clock::now() - last_change > 500ms) {
            hold = false; // the sender has sent what it may after the held one and waits
        }
    }
    hold = false;
    while (got < total && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(5ms);
    }
    const mdp::stats after = receiver.stats_snapshot();
    std::printf("span %llu, messages %llu, delivered %llu, dropped beyond the window %llu\n",
                static_cast<unsigned long long>(span),
                static_cast<unsigned long long>(total),
                static_cast<unsigned long long>(got.load()),
                static_cast<unsigned long long>(after.counters.window_span_dropped));
    CHECK_EQ(queued, total);
    CHECK_EQ(got.load(), total);
    CHECK_EQ(after.counters.window_span_dropped, 0u);
    done = true;
    eater.join();
    sender.stop();
    receiver.stop();
}

int main()
{
    callback_may_ask_the_context();
    a_sender_stays_within_the_span_of_the_receiver();
    std::atomic<int> handler_calls{ 0 };
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.max_pending_confirmations =
        5'000; // below the window of ids a peer's memory holds: more is not kept (statistics memory.span)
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

    send_distinct(c, 0);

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

    // The same peer against the default maximum of 1 000 000: the ids beyond what the window of the peer's memory holds
    // are dropped unconfirmed, so what is kept never reaches it and the instance goes on (a sender whose span is above the
    // receiver's cannot stop the receiver).
    mdp::config calm;
    calm.listen = mdp::resolve("127.0.0.1", "0");
    calm.on_error = [&](const mdp::error&) { handler_calls++; };
    mdp::context d(calm);
    d.start();
    const uint64_t span = d.stats_snapshot().memory.span;
    CHECK(span > 0);
    std::atomic<bool> d_done{ false };
    std::thread eater([&] {
        std::vector<mdp::received_message> in;
        while (!d_done) {
            in.clear();
            d.receive(in, 4096, 20ms);
        }
    });
    const uint64_t sent = send_distinct(d, 3 * span);
    CHECK(sent >= 3 * span);
    std::this_thread::sleep_for(300ms);
    const mdp::stats after = d.stats_snapshot();
    std::printf("span %llu, ids sent %llu, dropped beyond the window %llu, pending confirmations %llu\n",
                static_cast<unsigned long long>(span),
                static_cast<unsigned long long>(sent),
                static_cast<unsigned long long>(after.counters.window_span_dropped),
                static_cast<unsigned long long>(after.gauges.pending_confirmations));
    CHECK(!d.failed());
    CHECK(after.counters.window_span_dropped > 0);
    CHECK(after.gauges.pending_confirmations <= span);
    d_done = true;
    eater.join();
    d.stop();
    CHECK(handler_calls.load() == 1);
    return CHECK_RESULT();
}
