// The bytes of payload the library copies (stats.copies), through every pair of calls, counted exactly: a message sent with
// claim_message() and read with take() is copied by the engine once, when it places each received datagram into its block,
// and by nothing else in the library; send() adds the copy in, receive() the copy out, linearize() its own. The placement
// is pinned at the bytes received, also under loss, duplication and reordering (a block that arrives twice is placed once).
// Run by tools/check_payload_copies.py's twin in the mutation build (copy_on_commit must fail it).
#include "check.h"

#include "mdp/buffer.h"
#include "mdp/context.h"
#include "mdp/filter.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

mdp::config node(size_t block, bool lossy)
{
    std::string keys =
        std::string("memory_limit=") + (block >= 8192 ? "1G" : "512M") +
        "\nmax_peers=2\nlog_level=off\npeer_heartbeat_delay=5ms\npacket_retransmission_timeout=20ms\nblock_size=" +
        std::to_string(block) + "\n";
    mdp::config c = mdp::config::from_string(keys);
    c.listen = mdp::resolve("127.0.0.1", "0");
    static mdp::loss_filter_config loss = [] {
        mdp::loss_filter_config l;
        l.seed = 17;
        l.tx_drop = 0.05;
        l.rx_drop = 0.02;
        l.tx_duplicate = 0.05;
        l.tx_reorder = 0.2;
        return l;
    }();
    static std::vector<std::unique_ptr<mdp::loss_filter>> keep;
    if (lossy) {
        keep.push_back(std::make_unique<mdp::loss_filter>(loss));
        c.filter = keep.back()->hook();
    }
    return c;
}

template<class F>
bool wait_for(F pred)
{
    const auto end = std::chrono::steady_clock::now() + 60s;
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= end) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

enum class send_with : uint8_t
{
    send,
    claim_message
};
enum class read_with : uint8_t
{
    receive,
    take,
    take_linearize
};

const char* name(send_with s)
{
    return s == send_with::send ? "send" : "claim_message";
}
const char* name(read_with r)
{
    return r == read_with::receive ? "receive" : (r == read_with::take ? "take" : "take+linearize");
}

// One message of `size` bytes from one context to the other through the two calls named; the library's copies, by kind, are
// the ones the calls are said to make.
void one(size_t block, size_t size, send_with how_sent, read_with how_read, bool lossy)
{
    mdp::context a(node(block, lossy));
    mdp::context b(node(block, false));
    a.start();
    b.start();
    const mdp::peer_id to_b = a.connect(b.local_endpoint());
    auto s = a.open_sender(to_b);
    auto r = b.open_receiver();
    mdp::buffer bytes(size);
    std::fill(bytes.data(), bytes.data() + size, std::byte{ 5 });
    if (how_sent == send_with::send) {
        CHECK(a.send(to_b, bytes.cspan()).status == mdp::send_status::ok);
    } else {
        auto c = s->claim_message(size);
        CHECK(c.status == mdp::send_status::ok);
        for (const mdp::block_span& blk : c.claim.blocks()) {
            std::fill(blk.data, blk.data + blk.size, std::byte{ 5 });
        }
        CHECK(s->commit_message(c.claim).count == 1);
    }
    uint64_t got = 0;
    if (how_read == read_with::receive) {
        std::vector<mdp::received_message> in;
        CHECK(wait_for([&] { return b.receive(in, 1, 5ms) == 1; }));
        got = in.empty() ? 0 : in[0].payload.size();
    } else {
        std::vector<mdp::received_view> kept;
        CHECK(wait_for([&] {
            const auto views = r->take(1, 5ms);
            kept.insert(kept.end(), views.begin(), views.end());
            return !kept.empty();
        }));
        if (!kept.empty()) {
            got = kept[0].size;
            if (how_read == read_with::take_linearize) {
                mdp::buffer out(size);
                CHECK_EQ(mdp::linearize(kept[0], out.span()), size);
            }
        }
        r->release(1);
    }
    CHECK_EQ(got, size);
    CHECK(wait_for([&] { return a.stats_snapshot().counters.messages_confirmed >= 1; }));
    const uint64_t in = a.stats_snapshot().copies.in_bytes;
    const mdp::copy_stats sb = b.stats_snapshot().copies;
    const bool bad = in != (how_sent == send_with::send ? size : 0) || sb.placed_bytes != size ||
                     sb.out_bytes != (how_read == read_with::receive ? size : 0) ||
                     sb.linearized_bytes != (how_read == read_with::take_linearize ? size : 0);
    if (bad) {
        std::fprintf(stderr,
                     "block %zu size %zu %s -> %s%s: in %llu placed %llu out %llu linearized %llu\n",
                     block,
                     size,
                     name(how_sent),
                     name(how_read),
                     lossy ? " (loss)" : "",
                     static_cast<unsigned long long>(in),
                     static_cast<unsigned long long>(sb.placed_bytes),
                     static_cast<unsigned long long>(sb.out_bytes),
                     static_cast<unsigned long long>(sb.linearized_bytes));
    }
    CHECK_EQ(in, uint64_t{ how_sent == send_with::send ? size : 0 }); // claim_message(): the library copies nothing in
    CHECK_EQ(sb.placed_bytes, uint64_t{ size });                      // every received byte is placed once, and only that
    CHECK_EQ(sb.out_bytes, uint64_t{ how_read == read_with::receive ? size : 0 });
    CHECK_EQ(sb.linearized_bytes, uint64_t{ how_read == read_with::take_linearize ? size : 0 });
    CHECK_EQ(a.stats_snapshot().copies.placed_bytes, uint64_t{ 0 }); // nothing was sent to a
}

} // namespace

int main()
{
    for (const size_t block : { size_t{ 1024 }, size_t{ 4096 } }) {
        for (const size_t size : { size_t{ 100 }, block + 1, 2 * block, size_t{ 64 } * 1024, size_t{ 1 } << 20 }) {
            for (const send_with how_sent : { send_with::send, send_with::claim_message }) {
                for (const read_with how_read : { read_with::receive, read_with::take, read_with::take_linearize }) {
                    one(block, size, how_sent, how_read, false);
                }
            }
        }
        for (const size_t size : { 2 * block, size_t{ 64 } * 1024, size_t{ 1 } << 20 }) { // under loss, duplication, reordering
            one(block, size, send_with::claim_message, read_with::take, true);
            one(block, size, send_with::send, read_with::receive, true);
        }
    }
    return CHECK_RESULT();
}
