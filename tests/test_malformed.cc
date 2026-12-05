// Malformed datagrams are counted by reason, dropped, never read past the
// datagram, never confirmed and never delivered. These are the crafted
// datagrams that read out of bounds or used stale header bytes in the original
// receiver (sizes from the wire larger than the datagram, a datagram shorter
// than a header), and the empty message that called memcpy with a null
// pointer. Meant to be run under AddressSanitizer and UndefinedBehaviorSanitizer too.
#include "check.h"

#include "mdp/context.h"
#include "raw_packets.h"

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

static mdp::config loopback(const char* extra = "")
{
    mdp::config cfg = mdp::config::from_string(extra);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

template<class F>
static bool wait_for(F pred, std::chrono::milliseconds limit = 5s)
{
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return pred();
}

// Sends `p` until the instance counted one more datagram of any class.
static void inject(mdp::context& c, raw::socket_to& r, raw::bytes p)
{
    uint64_t before = c.stats_snapshot().counters.rx_packets;
    for (int i = 0; i < 100; i++) {
        r.send(p);
        if (wait_for([&] { return c.stats_snapshot().counters.rx_packets > before; }, 200ms)) {
            std::this_thread::sleep_for(30ms);
            return;
        }
    }
    CHECK(false);
}

int main()
{
    mdp::context c(loopback("checksum=crc32c"));
    c.start();
    raw::socket_to r(c.local_endpoint());

    // (a) a data datagram of 120 bytes that claims 16 MiB
    inject(c, r, raw::datagram(0, 0x102030405, raw::filled(100, 0xA).cspan(), 0x01000000).cspan());
    // (b) a confirmation that claims 0xFFFFFFF0 bytes
    inject(c, r, raw::datagram(0x81, 0, raw::words({ 0, raw::received(5) }).cspan(), 0xFFFFFFF0u).cspan());
    // (c) a datagram shorter than the header
    const std::byte one[1] = { std::byte{ 0xFF } };
    inject(c, r, one);
    // (d) an empty data message
    inject(c, r, raw::datagram(0, 0x0A0B0C, {}).cspan());
    // (e) a corrupt datagram: one payload bit flipped after the checksum was set
    {
        mdp::buffer d = raw::datagram(0, 7, raw::filled(30, 3).cspan());
        d.data()[25] ^= std::byte{ 0x10 };
        inject(c, r, d.cspan());
    }
    // (f) a block of a message that fits one datagram, and an id of 0
    inject(c, r, raw::datagram(0x20, 8, raw::filled(4, 1).cspan()).cspan());
    inject(c, r, raw::datagram(0, 0, raw::filled(4, 1).cspan()).cspan());
    // (g) a confirmation whose entry has no type
    inject(c, r, raw::confirmation(0, { 9 }).cspan());

    auto s = c.stats_snapshot();
    CHECK_EQ(s.counters.rx_packets, 8u);
    CHECK_EQ(s.counters.rx_malformed_packets, 8u);
    CHECK_EQ(s.counters.malformed_size_exceeds_datagram, 2u);
    CHECK_EQ(s.counters.malformed_short_header, 1u);
    CHECK_EQ(s.counters.malformed_empty_message, 1u);
    CHECK_EQ(s.counters.malformed_checksum, 1u);
    CHECK_EQ(s.counters.malformed_flags, 1u);
    CHECK_EQ(s.counters.malformed_block, 1u);
    CHECK_EQ(s.counters.malformed_id, 1u);
    CHECK_EQ(s.counters.rx_data_packets, 0u);
    CHECK_EQ(s.counters.messages_received, 0u);
    CHECK_EQ(s.counters.tx_confirmation_packets, 0u); // nothing was confirmed
    CHECK_EQ(s.peer_count, 0u);                       // and no malformed datagram created a peer

    std::vector<mdp::received_message> in;
    CHECK_EQ(c.receive(in, 10), 0u);

    // A well-formed message from the same socket still arrives, once.
    mdp::buffer good = raw::datagram(0, 1, raw::filled(40, 0x5A).cspan());
    inject(c, r, good.cspan());
    CHECK_EQ(c.receive(in, 10, 2s), 1u);
    CHECK_EQ(in[0].payload.size(), 40u);
    CHECK_EQ(c.stats_snapshot().counters.rx_data_packets, 1u);
    c.stop();

    // the default is off: no checksum is checked, an unsealed datagram is accepted
    mdp::context off(loopback());
    off.start();
    raw::socket_to r2(off.local_endpoint());
    inject(off, r2, raw::datagram(0, 1, raw::filled(10, 1).cspan(), -1, false).cspan());
    CHECK_EQ(off.stats_snapshot().counters.rx_data_packets, 1u);
    CHECK_EQ(off.stats_snapshot().counters.malformed_checksum, 0u);
    off.stop();
    return CHECK_RESULT();
}
