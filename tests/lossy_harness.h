// Two contexts in one process talking over loopback through seeded packet
// filters (loss, duplication, reordering); the receiving application verifies
// every payload and everything is held to the oracle (tests/oracle/oracle.h).
#pragma once

#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "oracle/oracle.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace lossy {

using namespace std::chrono_literals;

struct test_case
{
    std::string name;
    double loss = 0;      // per datagram, each direction
    double duplicate = 0; // per datagram, each direction
    double reorder = 0;   // per datagram, each direction
    int messages = 1000;
    size_t max_size = 1024;
    size_t rx_queue = 100000;  // delivery queue limit of the receiver
    int consumer_delay_us = 0; // the application is slow
    int sender_threads = 1;
    int consumer_threads = 1;
    uint64_t seed = 1;
    // Messages of exactly this size (0: sizes between 9 and max_size, a function of the tag).
    size_t fixed_size = 0;
    uint32_t delivered_repeats = 20;
    uint32_t retry_limit = 80;
    // Configuration of both contexts in addition to the common one ("key=value" lines).
    std::string config;
};

template<class F>
inline bool wait_for(F pred, std::chrono::milliseconds limit)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return pred();
}

// Payload: the sender's tag (8 bytes) followed by a pattern of the tag.
inline mdp::buffer make_payload(uint64_t tag, size_t max_size, size_t fixed_size = 0)
{
    size_t n = fixed_size ? fixed_size : 8 + oracle::pattern_size(tag, max_size - 8);
    mdp::buffer b(n);
    for (int i = 0; i < 8; i++) {
        b.data()[i] = static_cast<std::byte>(tag >> (8 * i));
    }
    oracle::fill_pattern(tag, b.span().subspan(8));
    return b;
}

inline bool payload_ok(std::span<const std::byte> p, size_t max_size, size_t fixed_size = 0)
{
    if (fixed_size && p.size() != fixed_size) {
        return false;
    }
    if (p.size() < 9) {
        return false;
    }
    uint64_t tag = 0;
    for (int i = 0; i < 8; i++) {
        tag |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
    }
    mdp::buffer expect(p.size() - 8);
    oracle::fill_pattern(tag, expect.span());
    return (fixed_size || p.size() == 8 + oracle::pattern_size(tag, max_size - 8)) &&
           std::memcmp(p.data() + 8, expect.data(), expect.size()) == 0;
}

inline mdp::config node_config(const test_case& c, uint64_t seed_offset, mdp::loss_filter& filter, size_t rx_queue)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=10ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "delivery_timeout=60s\n"
                                               "log_level=warn\n" +
                                               c.config);
    cfg.delivered_repeats = c.delivered_repeats;
    cfg.retransmission_retry_limit = c.retry_limit;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.max_rx_queue = rx_queue;
    (void)seed_offset;
    cfg.filter = filter.hook();
    return cfg;
}

struct outcome
{
    bool ok = true;
    std::string summary;
};

// Runs one case; failed checks are reported with CHECK (and the case name).
inline outcome run(const test_case& c)
{
    outcome out;
    mdp::loss_filter_config fc;
    fc.tx_drop = fc.rx_drop = 0; // loss is applied once per datagram: on the way out
    fc.tx_drop = c.loss;
    fc.tx_duplicate = c.duplicate / 2;
    fc.rx_duplicate = c.duplicate / 2;
    fc.tx_reorder = c.reorder / 2;
    fc.rx_reorder = c.reorder / 2;
    fc.max_reorder_delay = 20ms;
    fc.seed = c.seed * 2;
    mdp::loss_filter fa(fc);
    fc.seed = c.seed * 2 + 1;
    mdp::loss_filter fb(fc);

    mdp::context a(node_config(c, 0, fa, 100000));
    mdp::context b(node_config(c, 1, fb, c.rx_queue));
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    mdp::peer_id pa = b.connect(a.local_endpoint());
    (void)pa;

    oracle::reliable_channel orc;
    std::atomic<bool> senders_done{ false };
    std::atomic<bool> stop_all{ false };
    std::atomic<int> payload_errors{ 0 };
    std::atomic<int> sent_count{ 0 };

    // receiving application(s)
    std::vector<std::thread> consumers;
    for (int t = 0; t < c.consumer_threads; t++) {
        consumers.emplace_back([&] {
            std::vector<mdp::received_message> in;
            while (!stop_all) {
                in.clear();
                b.receive(in, 32, 20ms);
                for (auto& m : in) {
                    if (!payload_ok(m.payload.cspan(), c.max_size, c.fixed_size)) {
                        payload_errors++;
                    }
                    orc.received(0, m.id, m.payload.cspan());
                    if (c.consumer_delay_us) {
                        std::this_thread::sleep_for(std::chrono::microseconds(c.consumer_delay_us));
                    }
                }
            }
        });
    }
    // events of the sender
    std::mutex em;
    std::set<uint64_t> received_ev, delivered_ev, timeout_ev, delivery_timeout_ev;
    int event_errors = 0;
    std::thread events([&] {
        std::vector<mdp::event> ev;
        while (!stop_all) {
            ev.clear();
            a.poll_events(ev, 4096, 20ms);
            std::lock_guard<std::mutex> l(em);
            for (auto& e : ev) {
                bool fresh = true;
                switch (e.type) {
                    case mdp::event_type::received_by_peer:
                        fresh = received_ev.insert(e.id).second;
                        break;
                    case mdp::event_type::delivered_by_peer:
                        fresh = delivered_ev.insert(e.id).second;
                        break;
                    case mdp::event_type::timeout:
                        fresh = timeout_ev.insert(e.id).second;
                        orc.timed_out(0, e.id);
                        break;
                    case mdp::event_type::delivery_timeout:
                        fresh = delivery_timeout_ev.insert(e.id).second;
                        break;
                    case mdp::event_type::peer_restarted:
                        fresh = false; // the pair does not restart in these runs
                        break;
                    case mdp::event_type::datagram_exceeds_mtu:
                        fresh = false; // loopback carries every block size
                        break;
                    case mdp::event_type::refused_by_peer:
                        fresh = false; // nobody closes in these runs
                        break;
                }
                event_errors += fresh ? 0 : 1; // an event is produced once
            }
        }
    });

    // sending application(s)
    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::thread> senders;
    std::atomic<int> next_tag{ 1 };
    for (int t = 0; t < c.sender_threads; t++) {
        senders.emplace_back([&] {
            for (;;) {
                int tag = next_tag++;
                if (tag > c.messages) {
                    return;
                }
                mdp::buffer p = make_payload(static_cast<uint64_t>(tag), c.max_size, c.fixed_size);
                for (;;) {
                    // the oracle must know the id of a message before it can arrive
                    mdp::sent_message r = a.send(pb, p.cspan());
                    if (r.status == mdp::send_status::ok) {
                        orc.sent(0, r.id, p.cspan());
                        sent_count++;
                        break;
                    }
                    if (r.status != mdp::send_status::queue_full) {
                        payload_errors++;
                        return;
                    }
                    std::this_thread::sleep_for(1ms);
                }
            }
        });
    }
    for (auto& t : senders) {
        t.join();
    }
    senders_done = true;

    const auto limit = 180s;
    bool all_in = wait_for([&] { return orc.received_count() >= static_cast<size_t>(c.messages); }, limit);
    bool drained = wait_for(
        [&] {
            auto s = a.stats_snapshot();
            auto r = b.stats_snapshot();
            std::lock_guard<std::mutex> l(em);
            return s.gauges.pending_transmissions == 0 && s.gauges.pending_confirmations == 0 &&
                   r.gauges.pending_confirmations == 0 && r.gauges.delivery_queue_length == 0 &&
                   delivered_ev.size() + delivery_timeout_ev.size() >= static_cast<size_t>(c.messages);
        },
        limit);
    auto elapsed = std::chrono::steady_clock::now() - t0;
    std::this_thread::sleep_for(50ms);
    stop_all = true;
    for (auto& t : consumers) {
        t.join();
    }
    events.join();

    auto sa = a.stats_snapshot();
    auto sb = b.stats_snapshot();
    auto fail = [&](const std::string& what) {
        std::fprintf(stderr, "case '%s': %s\n", c.name.c_str(), what.c_str());
        out.ok = false;
        CHECK(false);
    };
    if (!all_in) {
        fail("not every message reached the application");
    }
    if (!drained) {
        fail("state did not drain to zero (pending " + std::to_string(sa.gauges.pending_transmissions) + " conf A " +
             std::to_string(sa.gauges.pending_confirmations) + " conf B " + std::to_string(sb.gauges.pending_confirmations) +
             " queue " + std::to_string(sb.gauges.delivery_queue_length) + ")");
    }
    for (auto& p : orc.verify(true)) {
        fail("oracle: " + p);
    }
    if (payload_errors != 0) {
        fail("payload pattern wrong or send failed");
    }
    {
        std::lock_guard<std::mutex> l(em);
        if (event_errors != 0) {
            fail("an event was produced twice");
        }
        if (received_ev.size() != static_cast<size_t>(c.messages) || !timeout_ev.empty()) {
            fail("received events " + std::to_string(received_ev.size()) + ", timeouts " + std::to_string(timeout_ev.size()));
        }
        if (delivered_ev.size() != static_cast<size_t>(c.messages)) {
            fail("delivered events " + std::to_string(delivered_ev.size()));
        }
    }
    if (orc.received_count() != static_cast<size_t>(c.messages) ||
        sb.counters.messages_delivered != static_cast<uint64_t>(c.messages)) {
        fail("delivered " + std::to_string(sb.counters.messages_delivered) + " of " + std::to_string(c.messages));
    }
    if (sa.peers.at(0).ccmid != static_cast<uint64_t>(c.messages)) {
        fail("watermark of the sender " + std::to_string(sa.peers.at(0).ccmid));
    }
    if (!wait_for([&] { return b.stats_snapshot().peers.at(0).pccmid == static_cast<uint64_t>(c.messages); }, 10s)) {
        fail("the receiver never learned the final watermark");
    }
    if (sa.counters.window_anomalies != 0 || sb.counters.window_anomalies != 0) {
        fail("window anomalies");
    }
    // (with few messages the seeded drops may all fall on service datagrams, the hello among them)
    if (c.loss > 0 && c.messages >= 500 && sa.counters.retransmissions_data == 0) {
        fail("loss without retransmissions");
    }
    if (c.duplicate > 0 && sb.counters.duplicates_dropped + sb.counters.stale_dropped == 0) {
        fail("duplication without duplicates dropped");
    }
    // the filter really dropped what it was asked to
    auto tx = fa.tx_counts();
    if (c.loss > 0 && tx.seen > 400) {
        double rate = static_cast<double>(tx.dropped) / static_cast<double>(tx.seen);
        double sigma = std::sqrt(c.loss * (1 - c.loss) / static_cast<double>(tx.seen));
        if (std::fabs(rate - c.loss) > 6 * sigma + 0.002) {
            fail("drop rate " + std::to_string(rate) + " differs from " + std::to_string(c.loss));
        }
    }
    char line[512];
    std::snprintf(line,
                  sizeof(line),
                  "%-28s n=%-6d %6.2fs  A: tx_data=%llu retx=%llu ignored=%llu | B: dup=%llu stale=%llu rxq_full=%llu "
                  "reordered=%llu | filter A tx drop=%llu/%llu",
                  c.name.c_str(),
                  c.messages,
                  std::chrono::duration<double>(elapsed).count(),
                  (unsigned long long)sa.counters.tx_data_packets,
                  (unsigned long long)sa.counters.retransmissions_data,
                  (unsigned long long)sa.counters.confirmations_ignored,
                  (unsigned long long)sb.counters.duplicates_dropped,
                  (unsigned long long)sb.counters.stale_dropped,
                  (unsigned long long)sb.counters.rx_queue_full,
                  (unsigned long long)sb.counters.reordered_seen,
                  (unsigned long long)tx.dropped,
                  (unsigned long long)tx.seen);
    out.summary = line;
    a.stop();
    b.stop();
    return out;
}

} // namespace lossy
