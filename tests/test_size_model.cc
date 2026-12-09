// The size model: block 1 / 4 / 8 KiB, packet = 20 + block, the whole bitmap of an incomplete
// message is one confirmation entry that fits one datagram, so a message has at most
// 8 * (block - 24) * block bytes.
//
//   - sizes from 1 byte to the maximum of the block size (the boundaries of blocks, exactly at
//     the maximum, one above it) through two real contexts: delivered bytes are identical at
//     every block size, the maximum + 1 is refused;
//   - on the wire: the confirmation of a message of the maximum size is exactly one datagram of
//     20 + block bytes; a message above the maximum is refused before anything is allocated.
//
// A message is at most a sixteenth of memory_limit (the 1 GiB default holds 64 MiB): the model's maximum at 4 KiB (127.2 MiB)
// needs 2 GiB, at 8 KiB (510.5 MiB) 8 GiB. `--heavy` also sends the maximum at 4 KiB, and checks the bitmap of the
// maximum at 8 KiB.
#include "blocks.h"
#include "lossy_harness.h"
#include "raw_packets.h"

#include <cstring>
#include <map>
#include <sys/mman.h>
#include <thread>

using namespace std::chrono_literals;

namespace {

mdp::config node(size_t block, const std::string& extra = "")
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=20ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "retransmission_retry_limit=80\n"
                                               "log_level=error\n"
                                               "block_size=" +
                                               std::to_string(block) + "\n" + extra);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    return cfg;
}

mdp::buffer pattern(size_t n, uint64_t seed)
{
    mdp::buffer b(n);
    oracle::fill_pattern(seed, b.span());
    return b;
}

// Sends one message of each size from one context to another and checks what arrives.
// Returns the hash of what was delivered, by size.
std::map<size_t, uint64_t> transfer(size_t block, const std::vector<size_t>& sizes, const std::string& extra = "")
{
    mdp::context a(node(block, extra));
    mdp::context b(node(block, extra));
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    std::map<size_t, uint64_t> hashes;
    for (size_t i = 0; i < sizes.size(); i++) {
        mdp::buffer m = pattern(sizes[i], 1000 + sizes[i]);
        auto r = a.send(pb, m.cspan());
        CHECK(r.status == mdp::send_status::ok);
        std::vector<mdp::received_message> in;
        size_t got = 0;
        auto end = std::chrono::steady_clock::now() + 300s;
        while (got == 0 && std::chrono::steady_clock::now() < end) {
            got = b.receive(in, 1, 100ms);
        }
        CHECK_EQ(got, 1u);
        if (got != 1) {
            break;
        }
        CHECK(in[0].payload.size() == m.size() && std::memcmp(in[0].payload.data(), m.data(), m.size()) == 0);
        hashes[sizes[i]] = oracle::fnv(in[0].payload.cspan());
    }
    auto s = b.stats_snapshot();
    CHECK_EQ(s.counters.messages_delivered, sizes.size());
    CHECK_EQ(s.counters.rx_malformed_packets, 0u);
    CHECK_EQ(s.gauges.incomplete_messages, 0u);
    CHECK_EQ(s.gauges.reassembly_bytes, 0u);
    // no datagram is longer than 20 + block
    CHECK(s.counters.rx_bytes <= s.counters.rx_packets * (20 + block));
    a.stop();
    b.stop();
    return hashes;
}

// The sizes every block size takes: around the block boundaries of all three, and the largest of 1 KiB.
std::vector<size_t> common_sizes()
{
    std::vector<size_t> v = { 1, 2, 100 };
    for (size_t b : { size_t(1024), size_t(4096), size_t(8192) }) {
        for (size_t k : { size_t(1), size_t(2), size_t(3), size_t(8) }) {
            for (long d : { -1L, 0L, 1L }) {
                v.push_back(k * b + d);
            }
        }
    }
    v.push_back(100000);
    v.push_back(1 << 20);
    v.push_back(mdp::max_message_size_for(1024)); // 7.8 MiB: the most 1 KiB blocks carry
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

// A read-only mapping of `n` bytes that costs no memory: for a message that is refused by its size alone.
struct big_view
{
    void* p;
    size_t n;
    explicit big_view(size_t n) : n(n)
    {
        p = mmap(nullptr, n, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        CHECK(p != MAP_FAILED);
    }
    ~big_view() { munmap(p, n); }
    std::span<const std::byte> span() const { return { static_cast<const std::byte*>(p), n }; }
};

// The most a message may be: the model's, which the memory limit lowers (a sixteenth of it is the most a message can be).
size_t effective_max(mdp::context& c)
{
    return static_cast<size_t>(c.stats_snapshot().memory.max_message_size);
}

void send_limit(size_t block)
{
    mdp::context a(node(block));
    mdp::context b(node(block));
    const size_t max = static_cast<size_t>(a.stats_snapshot().memory.max_send_message_size);
    CHECK(max <= mdp::max_message_size_for(block));
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    big_view v(max + 1);
    CHECK(a.send(pb, v.span()).status == mdp::send_status::message_too_large);
    CHECK(a.send(pb, v.span().first(max + 1 - 1000000)).status == mdp::send_status::ok); // a lower size is queued
    a.stop();
    b.stop();
    // a configured limit lower than the model's is honoured
    mdp::context c(node(block, "max_message_size=100000\n"));
    c.start();
    mdp::peer_id pc = c.connect(b.local_endpoint());
    CHECK(c.send(pc, v.span().first(100001)).status == mdp::send_status::message_too_large);
    CHECK(c.send(pc, v.span().first(100000)).status == mdp::send_status::ok);
    c.stop();
}

// The memory limit that holds a message of the model's maximum for this block size, to receive: a sixteenth of it.
std::string room_for_the_maximum(size_t block)
{
    const size_t need = (mdp::max_message_size_for(block) + block) * 16;
    return "memory_limit=" + std::to_string(std::max<size_t>(need, size_t(1) << 30)) + "\n";
}

// The first block of a message of the maximum size: the confirmation that reports it is exactly
// one datagram of 20 + block bytes (header, watermark, incarnation, id word, bitmap of block - 24 bytes).
void bitmap_fits_one_datagram(size_t block)
{
    const uint32_t max = static_cast<uint32_t>(mdp::max_message_size_for(block));
    const uint64_t blocks = mdp::max_blocks_for(block);
    mdp::context rx(node(block, room_for_the_maximum(block)));
    CHECK_EQ(effective_max(rx), size_t(max));
    rx.start();
    raw::socket_to r(rx.local_endpoint());
    auto first_block = [&](uint64_t id, uint32_t total) {
        return raw::block_datagram(id, total, 0, raw::filled(block, 7).cspan());
    };
    // a message one byte above the maximum cannot be confirmed in one datagram: refused
    r.send(first_block(2, max + 1).cspan());
    CHECK(lossy::wait_for([&] { return rx.stats_snapshot().counters.blocks_oversized == 1; }, 5s));
    CHECK_EQ(rx.stats_snapshot().gauges.incomplete_messages, 0u);
    // the maximum is accepted
    r.send(first_block(1, max).cspan());
    CHECK(lossy::wait_for([&] { return rx.stats_snapshot().gauges.incomplete_messages == 1; }, 5s));
    CHECK_EQ(rx.stats_snapshot().gauges.reassembly_bytes, size_t(max) + (block - 24));
    size_t seen = 0;
    auto end = std::chrono::steady_clock::now() + 5s;
    while (seen == 0 && std::chrono::steady_clock::now() < end) {
        mdp::buffer buf(65536);
        ssize_t n = ::recv(r.fd, buf.data(), buf.size(), MSG_DONTWAIT);
        if (n <= 0) {
            std::this_thread::sleep_for(2ms);
            continue;
        }
        auto p = mdp::wire::parse(buf.cspan().first(static_cast<size_t>(n)), false, false, block);
        if (p.cls != mdp::wire::pkt_class::confirmation) {
            continue;
        }
        seen++;
        CHECK_EQ(static_cast<size_t>(n), 20 + block); // exactly the size of a data datagram
        size_t entries = 0;
        auto w = p.for_each_entry([&](uint64_t) { return blocks; },
                                  [&](const mdp::wire::entry_view& e) {
                                      entries++;
                                      CHECK_EQ(e.id, 1u);
                                      CHECK_EQ(e.bits.size(), block - 24);
                                      CHECK(mdp::blocks::bit_get(e.bits, 0) && !mdp::blocks::bit_get(e.bits, 1) &&
                                            !mdp::blocks::bit_get(e.bits, blocks - 1));
                                  });
        CHECK(w == mdp::wire::walk::complete);
        CHECK_EQ(entries, 1u);
    }
    CHECK_EQ(seen, 1u);
    rx.stop();
}

} // namespace

int main(int argc, char** argv)
{
    const bool heavy = argc > 1 && std::strcmp(argv[1], "--heavy") == 0;
    // The maximum of 4 KiB blocks needs 2 GiB of memory to receive, that of 8 KiB blocks 8 GiB: that one is heavy.
    for (size_t block : { size_t(1024), size_t(4096), size_t(8192) }) {
        send_limit(block);
        if (block != 8192 || heavy) {
            bitmap_fits_one_datagram(block);
        }
    }
    const auto sizes = common_sizes();
    auto reference = transfer(1024, sizes);
    CHECK_EQ(reference.size(), sizes.size());
    for (size_t block : { size_t(4096), size_t(8192) }) {
        // the same bytes at every block size
        CHECK(transfer(block, sizes) == reference);
    }
    if (heavy) {
        // Two instances at the room the maximum needs: 4 KiB blocks only (2 x 2 GiB); 8 KiB blocks would take 2 x 8 GiB. One
        // peer each: the send blocks are guaranteed to the peers in equal parts, and the largest message a sender can hold is
        // the pool less the guarantees of the others (memory.max_send_message_size).
        const size_t max = mdp::max_message_size_for(4096);
        auto h = transfer(4096, { max - 1, max }, room_for_the_maximum(4096) + "max_peers=1\n");
        CHECK_EQ(h.size(), 2u);
    }
    return CHECK_RESULT();
}
