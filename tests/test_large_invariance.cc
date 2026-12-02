// Invariance of large messages: the same messages sent with different
// block size (1 KiB, 4 KiB, 8 KiB), with and without loss, deliver the same
// bytes; one message and the same bytes split by the application into smaller
// messages deliver the same concatenation.
#include "lossy_harness.h"

#include <map>

using namespace std::chrono_literals;

namespace {

using delivered_set = std::map<uint64_t, mdp::buffer>; // message id -> bytes

mdp::config node(const std::string& extra, mdp::loss_filter* filter)
{
    mdp::config cfg = mdp::config::from_string("packet_retransmission_timeout=10ms\n"
                                               "peer_heartbeat_delay=5ms\n"
                                               "retransmission_retry_limit=80\n"
                                               "delivered_repeats=8\n"
                                               "log_level=warn\n" +
                                               extra);
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    if (filter) {
        cfg.filter = filter->hook();
    }
    return cfg;
}

// Sends `messages` from one context to another (ids 1..n in order) and returns what the
// application of the receiver got.
delivered_set transfer(const std::vector<mdp::buffer>& messages, size_t block_size, double loss, uint64_t seed)
{
    mdp::loss_filter_config fc;
    fc.tx_drop = loss;
    fc.max_reorder_delay = 10ms;
    fc.tx_reorder = loss > 0 ? 0.1 : 0;
    fc.seed = seed;
    mdp::loss_filter fa(fc);
    fc.seed = seed + 1;
    mdp::loss_filter fb(fc);
    std::string extra = "block_size=" + std::to_string(block_size) + "\n";
    mdp::context a(node(extra, loss > 0 ? &fa : nullptr));
    mdp::context b(node(extra, loss > 0 ? &fb : nullptr));
    a.start();
    b.start();
    mdp::peer_id pb = a.connect(b.local_endpoint());
    for (const auto& m : messages) {
        mdp::sent_message r;
        while ((r = a.send(pb, m.cspan())).status == mdp::send_status::queue_full) {
            std::this_thread::sleep_for(1ms);
        }
        CHECK(r.status == mdp::send_status::ok);
    }
    delivered_set got;
    auto end = std::chrono::steady_clock::now() + 120s;
    std::vector<mdp::received_message> in;
    while (got.size() < messages.size() && std::chrono::steady_clock::now() < end) {
        in.clear();
        b.receive(in, 16, 50ms);
        for (auto& m : in) {
            CHECK(got.emplace(m.id, std::move(m.payload)).second); // each message once
        }
    }
    CHECK_EQ(got.size(), messages.size());
    a.stop();
    b.stop();
    return got;
}

mdp::buffer bytes_of(size_t n, uint64_t seed)
{
    mdp::buffer b(n);
    oracle::fill_pattern(seed, b.span());
    return b;
}

bool same(const delivered_set& x, const delivered_set& y)
{
    if (x.size() != y.size()) {
        return false;
    }
    for (const auto& [id, buf] : x) {
        auto it = y.find(id);
        if (it == y.end() || it->second.size() != buf.size() || std::memcmp(it->second.data(), buf.data(), buf.size()) != 0) {
            return false;
        }
    }
    return true;
}

} // namespace

int main()
{
    // sizes around the block boundaries of all three block sizes
    std::vector<mdp::buffer> set;
    uint64_t seed = 1;
    for (size_t n : { size_t(1),
                      size_t(100),
                      size_t(1023),
                      size_t(1024),
                      size_t(1025),
                      size_t(2 * 1024),
                      size_t(2 * 1024 + 1),
                      size_t(4095),
                      size_t(4096),
                      size_t(4097),
                      size_t(8191),
                      size_t(8192),
                      size_t(8193),
                      size_t(5000),
                      size_t(70000),
                      size_t(1 << 20),
                      size_t(5 << 20) }) {
        set.push_back(bytes_of(n, seed++));
    }
    auto reference = transfer(set, 1024, 0, 1);
    for (size_t i = 0; i < set.size(); i++) {
        const auto& got = reference.at(i + 1);
        CHECK(got.size() == set[i].size() && std::memcmp(got.data(), set[i].data(), got.size()) == 0);
    }
    // the delivered bytes are the same at every block size
    for (size_t block : { size_t(4096), size_t(8192) }) {
        CHECK(same(reference, transfer(set, block, 0, 2)));
    }
    // loss changes the time, never the answer
    CHECK(same(reference, transfer(set, 1024, 0.15, 3)));
    CHECK(same(reference, transfer(set, 4096, 0.15, 4)));
    CHECK(same(reference, transfer(set, 8192, 0.15, 5)));

    // one message, or the same bytes split by the application
    mdp::buffer whole = bytes_of(400000, 99);
    std::vector<mdp::buffer> single;
    single.emplace_back(whole.cspan());
    delivered_set one = transfer(single, 1024, 0, 5);
    for (size_t piece : { size_t(1000), size_t(1024), size_t(7777), size_t(123456) }) {
        std::vector<mdp::buffer> parts;
        for (size_t off = 0; off < whole.size(); off += piece) {
            parts.emplace_back(whole.cspan().subspan(off, std::min(piece, whole.size() - off)));
        }
        auto got = transfer(parts, 1024, 0.05, 6 + piece);
        mdp::buffer joined(whole.size());
        size_t at = 0;
        for (auto& [id, buf] : got) { // ids are in the order of the calls
            std::memcpy(joined.data() + at, buf.data(), buf.size());
            at += buf.size();
        }
        CHECK_EQ(at, whole.size());
        CHECK(std::memcmp(joined.data(), one.at(1).data(), whole.size()) == 0);
    }
    std::printf("invariance: %zu messages at packet sizes 576/1500/9000 (loss 0 and 15%%) and 4 splits of 400000 bytes: %s\n",
                set.size(),
                check::failures() ? "FAILED" : "identical");
    return CHECK_RESULT();
}
