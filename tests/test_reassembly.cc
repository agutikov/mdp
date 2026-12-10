// Reassembly limits and malformed blocks, against a context fed through a plain
// UDP socket: sizes announced on the wire are checked against the limits before
// anything is allocated, blocks over a limit are dropped unconfirmed and
// counted, a flood of incomplete messages stays at the configured bound and the
// context recovers (the flood expires, a real transfer then completes).
// Meant to be run under the sanitizers too.
#include "check.h"

#include "blocks.h"

#include "lossy_harness.h"
#include "raw_packets.h"

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

namespace {

mdp::config loopback(const std::string& extra)
{
    mdp::config cfg = mdp::config::from_string("memory_limit=256M\nmax_peers=8\n" + extra);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
bool wait_for(F pred, std::chrono::milliseconds limit = 5s)
{
    return lossy::wait_for(pred, limit);
}

constexpr size_t P = 1024; // block size (the default)

// Block `b` of a message of `total` bytes with the payload the wire format asks for;
// `payload` overrides its length to make a malformed one.
mdp::buffer block(uint64_t id, uint32_t total, uint32_t b, int64_t payload = -1)
{
    size_t len = payload >= 0 ? static_cast<size_t>(payload) : mdp::blocks::block_length(total, P, b);
    return raw::block_datagram(id, total, b, raw::filled(len, static_cast<uint8_t>(id)).cspan());
}

// Sends `d` and waits until the context has counted one more datagram.
void inject(mdp::context& c, raw::socket_to& r, const mdp::buffer& d)
{
    uint64_t before = c.stats_snapshot().counters.rx_packets;
    for (int i = 0; i < 100; i++) {
        r.send(d.cspan());
        if (wait_for([&] { return c.stats_snapshot().counters.rx_packets > before; }, 200ms)) {
            return;
        }
    }
    CHECK(false);
}

size_t window_cost(uint64_t total)
{
    return total + mdp::wire::window_bytes(mdp::blocks::block_count(total, P));
}

} // namespace

// Limits by message count and by bytes, and recovery after the flood expires.
static void flood_stays_at_the_bound()
{
    constexpr uint32_t N = 1 << 20; // each announced message: 1 MiB
    mdp::context rx(loopback("max_incomplete_messages=4\n"
                             "max_message_size=2M\n"
                             "max_reassembly_bytes=64M\n"
                             "reassembly_timeout=5s\n" // far above what passes before the case below looks at the flood
                             "packet_retransmission_timeout=20ms\n"
                             "peer_heartbeat_delay=10ms\n"
                             "log_level=error\n"));
    rx.start();
    raw::socket_to r(rx.local_endpoint());
    for (uint64_t id = 1; id <= 100; id++) {
        inject(rx, r, block(id, N, 0));
    }
    auto s = rx.stats_snapshot();
    CHECK_EQ(s.counters.blocks_received, 100u);
    CHECK_EQ(s.gauges.incomplete_messages, 4u);
    CHECK_EQ(s.gauges.reassembly_bytes, 4 * window_cost(N));
    CHECK_EQ(s.counters.blocks_dropped_limit, 96u);
    CHECK_EQ(s.counters.rx_data_packets, 100u); // they are well-formed datagrams
    CHECK_EQ(s.counters.rx_malformed_packets, 0u);
    // the four accepted messages are reported, the 96 others are not confirmed in any way
    std::set<uint64_t> reported;
    {
        auto end = std::chrono::steady_clock::now() + 300ms;
        while (std::chrono::steady_clock::now() < end) {
            std::byte buf[2048];
            ssize_t n = ::recv(r.fd, buf, sizeof(buf), MSG_DONTWAIT);
            if (n <= 0) {
                std::this_thread::sleep_for(2ms);
                continue;
            }
            auto p = mdp::wire::parse(std::span<const std::byte>(buf, static_cast<size_t>(n)), false, false, P);
            if (p.cls == mdp::wire::pkt_class::confirmation) {
                p.for_each_entry([](uint64_t) { return mdp::blocks::block_count(N, P); },
                                 [&](const mdp::wire::entry_view& e) { reported.insert(e.id); });
            }
        }
    }
    CHECK((reported == std::set<uint64_t>{ 1, 2, 3, 4 }));

    // A real transfer from a real context meanwhile: its blocks are dropped
    // unconfirmed while the flood holds the slots, the sender retransmits, and the
    // message is delivered intact once the flood has expired.
    mdp::config acfg = loopback("packet_retransmission_timeout=20ms\n"
                                "peer_heartbeat_delay=10ms\n"
                                "retransmission_retry_limit=80\n"
                                "max_message_size=2M\n"
                                "log_level=error\n");
    mdp::context a(acfg);
    a.start();
    mdp::peer_id pb = a.connect(rx.local_endpoint());
    mdp::buffer msg = lossy::make_payload(77, 0, 300000);
    auto sent = a.send(pb, msg.cspan());
    CHECK(sent.status == mdp::send_status::ok);
    std::vector<mdp::received_message> in;
    CHECK_EQ(rx.receive(in, 1, 700ms), 0u); // the flood still holds every slot
    CHECK(rx.stats_snapshot().counters.blocks_dropped_limit > 96u);
    CHECK_EQ(rx.stats_snapshot().gauges.incomplete_messages, 4u);
    CHECK(rx.stats_snapshot().gauges.reassembly_bytes <= 4 * window_cost(N));
    CHECK_EQ(rx.receive(in, 1, 8s), 1u); // admitted after the expiry of the flood
    CHECK(in.size() == 1 && in[0].payload.size() == msg.size() &&
          std::memcmp(in[0].payload.data(), msg.data(), msg.size()) == 0);
    // The first slot that is free admits the message: the others of the flood, sent one after another, may expire a little
    // later.
    const auto expiry_end = std::chrono::steady_clock::now() + 8s;
    while (rx.stats_snapshot().counters.reassemblies_expired < 4 && std::chrono::steady_clock::now() < expiry_end) {
        std::this_thread::sleep_for(2ms);
    }
    s = rx.stats_snapshot();
    CHECK_EQ(s.counters.reassemblies_expired, 4u);
    CHECK_EQ(s.gauges.incomplete_messages, 0u);
    CHECK_EQ(s.gauges.reassembly_bytes, 0u);
    a.stop();
    rx.stop();
}

static void byte_limit()
{
    constexpr uint32_t N = 1 << 20;
    // room for three messages of 1 MiB and their bitmaps, not for a fourth
    mdp::context rx(loopback("max_incomplete_messages=1000\n"
                             "max_message_size=2M\n"
                             "max_reassembly_bytes=" +
                             std::to_string(3 * window_cost(N) + 1000) + "\nlog_level=error\n"));
    rx.start();
    raw::socket_to r(rx.local_endpoint());
    for (uint64_t id = 1; id <= 6; id++) {
        inject(rx, r, block(id, N, 0));
    }
    auto s = rx.stats_snapshot();
    CHECK_EQ(s.gauges.incomplete_messages, 3u);
    CHECK_EQ(s.gauges.reassembly_bytes, 3 * window_cost(N));
    CHECK_EQ(s.counters.blocks_dropped_limit, 3u);
    // more blocks of an accepted message need no new memory
    inject(rx, r, block(2, N, 1));
    inject(rx, r, block(2, N, 2));
    s = rx.stats_snapshot();
    CHECK_EQ(s.gauges.incomplete_messages, 3u);
    CHECK_EQ(s.gauges.reassembly_bytes, 3 * window_cost(N));
    CHECK_EQ(s.counters.blocks_dropped_limit, 3u);
    // the sender gives up on message 3 (its watermark passes it): the memory returns at once
    inject(rx, r, raw::confirmation(3, {}, rx.incarnation()));
    CHECK(wait_for([&] { return rx.stats_snapshot().gauges.incomplete_messages == 0; }));
    CHECK_EQ(rx.stats_snapshot().gauges.reassembly_bytes, 0u);
    rx.stop();
}

static void malformed_and_refused_blocks()
{
    mdp::context rx(loopback("max_message_size=100000\n"
                             "log_level=error\n"));
    rx.start();
    raw::socket_to r(rx.local_endpoint());
    // size above max_message_size: refused before anything is allocated, announced size 4 GiB - 1 included
    inject(rx, r, block(1, 100001, 0));
    inject(rx, r, block(2, 0xFFFFFFFFu, 0));
    inject(rx, r, block(3, 0xFFFFFFFFu, 7));
    auto s = rx.stats_snapshot();
    CHECK_EQ(s.counters.blocks_oversized, 3u);
    CHECK_EQ(s.gauges.incomplete_messages, 0u);
    CHECK_EQ(s.gauges.reassembly_bytes, 0u);
    // the limit itself is accepted
    inject(rx, r, block(5, 100000, 0));
    CHECK_EQ(rx.stats_snapshot().gauges.incomplete_messages, 1u);
    // a block beyond the count, an empty block, a message that fits one datagram, a block of the
    // wrong length (the last one padded, an inner one short): malformed
    inject(rx, r, block(6, 5000, 5)); // 5 blocks: 0..4
    inject(rx, r, block(6, 5000, 0, 0));
    inject(rx, r, block(6, P, 0)); // fits
    inject(rx, r, block(6, 5000, 4, P));
    inject(rx, r, block(6, 5000, 1, P - 8));
    s = rx.stats_snapshot();
    CHECK_EQ(s.counters.malformed_block, 5u);
    CHECK_EQ(s.counters.rx_malformed_packets, 5u);
    CHECK_EQ(s.gauges.incomplete_messages, 1u);
    // blocks of one message must agree on the size
    inject(rx, r, block(7, 5000, 0));
    inject(rx, r, block(7, 5001, 1)); // other size
    inject(rx, r, block(7, 5000, 1)); // fine
    inject(rx, r, block(7, 5000, 1)); // duplicate
    s = rx.stats_snapshot();
    CHECK_EQ(s.counters.blocks_mismatch, 1u);
    CHECK_EQ(s.counters.blocks_duplicate, 1u);
    CHECK_EQ(s.counters.blocks_received, 3u + 1u + 4u); // well-formed block datagrams (the malformed are not)
    CHECK_EQ(s.gauges.incomplete_messages, 2u);
    // nothing was confirmed as received: no message is complete
    std::vector<mdp::received_message> in;
    CHECK_EQ(rx.receive(in, 10), 0u);
    CHECK_EQ(s.counters.messages_delivered, 0u);
    rx.stop();
}

// Blocks of a message that arrive in any order, duplicated, produce it once.
static void complete_message_from_raw_blocks()
{
    mdp::context rx(loopback("log_level=error\n"));
    rx.start();
    raw::socket_to r(rx.local_endpoint());
    const uint32_t n = 3 * P + 100; // 4 blocks
    mdp::buffer msg = lossy::make_payload(5, 0, n);
    auto datagram = [&](uint32_t b) {
        mdp::buffer d(mdp::blocks::block_length(n, P, b));
        std::memcpy(d.data(), msg.data() + b * P, d.size());
        return raw::block_datagram(9, n, b, d.cspan());
    };
    for (uint32_t b : { 3u, 1u, 1u, 0u, 3u, 2u, 0u }) {
        inject(rx, r, datagram(b));
    }
    std::vector<mdp::received_message> in;
    CHECK_EQ(rx.receive(in, 10, 2s), 1u);
    CHECK(in[0].payload.size() == n && std::memcmp(in[0].payload.data(), msg.data(), n) == 0);
    CHECK_EQ(rx.receive(in, 10, 100ms), 0u);
    auto s = rx.stats_snapshot();
    CHECK_EQ(s.counters.blocks_duplicate, 3u); // 1, 3 and 0 again (the last one after completion: a duplicate message)
    CHECK_EQ(s.counters.messages_delivered, 1u);
    CHECK_EQ(s.gauges.incomplete_messages, 0u);
    CHECK_EQ(s.gauges.reassembly_bytes, 0u);
    rx.stop();
}

int main()
{
    malformed_and_refused_blocks();
    complete_message_from_raw_blocks();
    byte_limit();
    flood_stays_at_the_bound();
    return CHECK_RESULT();
}
