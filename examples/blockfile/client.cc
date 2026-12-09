// The client of the blockfile example and its load: random 4 KiB reads and writes of the server's file, a fixed number
// outstanding on each connection (see protocol.h and ../README.md).
//
//   blockfile_client <ip> <port> [--connections N] [--depth N] [--read-percent N] [--seconds N | --ops N]
//                    [--span BLOCKS] [--seed N] [--check] [--local IP]
//
// Each connection is a context of its own (a UDP port of its own) driven by a thread of its own. --ops: that many
// operations on each connection instead of a duration. --span: use blocks 0 .. BLOCKS-1 instead of the whole file.
// --check: every block read must hold what this client writes to that block number, or zeros. Exit status 1 when an
// operation failed or a checked block was wrong.
#include "protocol.h"

#include "mdp/batch.h"
#include "mdp/context.h"
#include "mdp/histogram.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

using steady = std::chrono::steady_clock;

struct options
{
    std::string ip;
    std::string port;
    std::string local = "0.0.0.0";
    unsigned connections = 4;
    unsigned depth = 128;
    unsigned read_percent = 70;
    unsigned seconds = 10;
    uint64_t ops = 0;  // per connection; 0: run for `seconds`
    uint64_t span = 0; // 0: the whole file
    uint64_t seed = 1;
    bool check = false;
};

// Latencies in microseconds counted in the bins of the library's histogram (mdp/histogram.h), so that nothing is
// allocated for a sample; a percentile is the upper bound of its bin, at most 12.5 % above the sample. The library's own
// histogram cannot be added to another one, and the connections' are.
class latencies
{
public:
    void record(uint64_t us)
    {
        bins_[mdp::histogram_layout::index(us)]++;
        count_++;
    }

    void add(const latencies& other)
    {
        for (size_t i = 0; i < bins_.size(); i++) {
            bins_[i] += other.bins_[i];
        }
        count_ += other.count_;
    }

    uint64_t count() const { return count_; }

    uint64_t percentile(uint64_t p) const
    {
        uint64_t seen = 0;
        for (size_t i = 0; i < bins_.size(); i++) {
            seen += bins_[i];
            if (count_ != 0 && seen > (count_ - 1) * p / 100) {
                return mdp::histogram_layout::upper_bound(i);
            }
        }
        return 0;
    }

private:
    std::array<uint64_t, mdp::histogram_layout::buckets> bins_{};
    uint64_t count_ = 0;
};

struct result
{
    latencies reads;
    latencies writes;
    uint64_t confirmations = 0;
    uint64_t error_replies = 0;
    uint64_t unanswered = 0;
    uint64_t never_written = 0; // checked blocks that were zeros
    uint64_t wrong = 0;
    uint64_t file_blocks = 0;
    steady::time_point started;
    steady::time_point ended;
    std::string error;
};

// What every 8-byte word of block `n` holds once written; never 0.
uint64_t pattern(uint64_t n)
{
    return (n + 1) * 0x9e3779b97f4a7c15ULL;
}

// A block of every word the same.
void fill(std::byte* block, uint64_t word)
{
    for (size_t at = 0; at < blockfile::block_bytes; at += sizeof word) {
        blockfile::store<uint64_t>(block + at, word);
    }
}

// The requests sent and not answered, found by the id the library gave the request. Ids follow one another, so the
// requests are a window of them in a ring: nothing is allocated for one.
class outstanding
{
public:
    struct operation
    {
        bool read = false;
        uint64_t block = 0;
        steady::time_point sent;
    };

    explicit outstanding(size_t depth) : ring_(std::bit_ceil(depth * 2)), live_(ring_.size(), false) {}

    size_t size() const { return count_; }

    // How many more requests the window holds: fewer than the ring while the oldest still waits.
    size_t room() const { return ring_.size() - (next_ - oldest_); }

    void add(mdp::msg_id id, const operation& op)
    {
        if (count_ == 0) {
            oldest_ = id;
        }
        ring_[id % ring_.size()] = op;
        live_[id % ring_.size()] = true;
        next_ = id + 1;
        count_++;
    }

    // The request `id` and its removal; nullptr when it is not waiting.
    const operation* remove(mdp::msg_id id)
    {
        if (id < oldest_ || id >= next_ || !live_[id % ring_.size()]) {
            return nullptr;
        }
        live_[id % ring_.size()] = false;
        count_--;
        const operation* op = &ring_[id % ring_.size()];
        while (oldest_ < next_ && !live_[oldest_ % ring_.size()]) {
            oldest_++;
        }
        return op; // valid until the next add()
    }

private:
    std::vector<operation> ring_;
    std::vector<bool> live_;
    mdp::msg_id oldest_ = 0;
    mdp::msg_id next_ = 0;
    size_t count_ = 0;
};

class connection
{
public:
    connection(const options& opt, unsigned index) : opt_(opt), random_(opt.seed + index), waiting_(opt.depth)
    {
        staged_.reserve(opt.depth);
    }

    void run(std::latch& ready, result& out)
    {
        bool counted = false;
        try {
            mdp::config cfg;
            blockfile::configure(cfg);
            cfg.listen = mdp::resolve(opt_.local, "0");
            cfg.on_peer_restarted = [this](mdp::peer_id, const mdp::endpoint&) { server_restarted_ = true; };
            mdp::context ctx(cfg);
            ctx.start();
            const mdp::peer_id server = ctx.connect(mdp::resolve(opt_.ip, opt_.port));
            out.file_blocks = ask_size(ctx, server);
            counted = true;
            ready.arrive_and_wait(); // the load of all connections starts together
            load(ctx, server, out);
            ctx.stop(std::chrono::milliseconds(1000));
        } catch (const std::exception& e) {
            out.error = e.what();
            if (dynamic_cast<const mdp::mtu_error*>(&e) != nullptr) {
                out.error += "; blockfile needs an MTU of at least 8240 (loopback, jumbo frames)";
            }
            if (!counted) {
                ready.count_down();
            }
        }
    }

private:
    // The size of the file, asked once with the single calls: the load that follows uses the batch calls.
    uint64_t ask_size(mdp::context& ctx, mdp::peer_id server)
    {
        std::array<std::byte, blockfile::header_bytes> message{};
        blockfile::encode(message.data(), { .kind = blockfile::type::info });
        if (const auto sent = ctx.send(server, message); sent.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("send: ") + mdp::to_string(sent.status));
        }
        std::vector<mdp::received_message> batch;
        const auto deadline = steady::now() + std::chrono::seconds(5);
        while (steady::now() < deadline && !ctx.failed()) {
            batch.clear();
            ctx.receive(batch, 1, std::chrono::milliseconds(100));
            for (const auto& m : batch) {
                const auto h = blockfile::decode(m.payload.cspan());
                if (h && h->kind == blockfile::type::info_reply) {
                    if (h->result != blockfile::status::ok) {
                        throw std::runtime_error("the file belongs to another client");
                    }
                    return h->arg;
                }
            }
        }
        throw std::runtime_error("no answer from the server");
    }

    // Writes `want` requests into the slots the library sends from, and sends them with one call.
    void issue(mdp::batch_sender& sender, size_t want, uint64_t span, steady::time_point now)
    {
        const mdp::claim_result claim = sender.claim(want);
        if (claim.slots.empty()) {
            if (claim.status != mdp::send_status::queue_full) { // else: room comes back with the outcomes read
                throw std::runtime_error(std::string("claim: ") + mdp::to_string(claim.status));
            }
            return;
        }
        staged_.clear();
        for (mdp::send_slot& slot : claim.slots) {
            const bool read = random_() % 100 < opt_.read_percent;
            const uint64_t block = random_() % span;
            blockfile::encode(slot.data, { .kind = read ? blockfile::type::read : blockfile::type::write, .arg = block });
            slot.size = blockfile::header_bytes;
            if (!read) {
                fill(slot.data + blockfile::header_bytes, pattern(block));
                slot.size = blockfile::max_message;
            }
            staged_.push_back({ .read = read, .block = block, .sent = now });
        }
        const mdp::commit_result done = sender.commit(claim.slots.size());
        if (done.count != claim.slots.size()) {
            throw std::runtime_error(std::string("commit: ") + mdp::to_string(done.status));
        }
        for (size_t i = 0; i < staged_.size(); i++) {
            waiting_.add(done.first + i, staged_[i]);
        }
        issued_ += done.count;
    }

    // A reply: the request it answers is done.
    void complete(mdp::msg_id id,
                  blockfile::status status,
                  std::span<const std::byte> data,
                  steady::time_point now,
                  result& out)
    {
        const outstanding::operation* op = waiting_.remove(id);
        if (op == nullptr) {
            return;
        }
        const auto us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - op->sent).count());
        if (status != blockfile::status::ok) {
            out.error_replies++;
        } else if (op->read) {
            out.reads.record(us);
            if (opt_.check) {
                check(op->block, data, out);
            }
        } else {
            out.writes.record(us);
        }
        out.ended = now;
    }

    static void check(uint64_t block, std::span<const std::byte> data, result& out)
    {
        const uint64_t first = blockfile::load<uint64_t>(data.data());
        bool same = first == 0 || first == pattern(block);
        for (size_t at = 8; same && at < data.size(); at += 8) {
            same = blockfile::load<uint64_t>(data.data() + at) == first;
        }
        if (!same) {
            out.wrong++;
        } else if (first == 0) {
            out.never_written++;
        }
    }

    void take(const mdp::received_view& m, steady::time_point now, result& out)
    {
        const auto h = blockfile::decode(m.payload);
        if (!h) {
            return;
        }
        if (h->kind == blockfile::type::read_data) {
            complete(h->arg, h->result, m.payload.subspan(blockfile::header_bytes), now, out);
        } else if (h->kind == blockfile::type::written) {
            out.confirmations += h->result == blockfile::status::ok ? 1 : 0;
            for (size_t i = 0; i < h->count; i++) {
                const size_t at = blockfile::header_bytes + i * blockfile::id_bytes;
                complete(blockfile::load<uint64_t>(m.payload.data() + at), h->result, {}, now, out);
            }
        }
    }

    // Reads how the requests ended: one that was not delivered will not be answered.
    void ended(mdp::batch_sender& sender, result& out)
    {
        std::array<mdp::completion, 16> ranges{};
        for (size_t n = sender.completed(ranges); n != 0; n = sender.completed(ranges)) {
            for (size_t i = 0; i < n; i++) {
                for (uint32_t k = 0; k < ranges[i].count && ranges[i].outcome != mdp::event_type::delivered; k++) {
                    out.unanswered += waiting_.remove(ranges[i].first + k) != nullptr ? 1 : 0;
                }
            }
        }
    }

    void load(mdp::context& ctx, mdp::peer_id server, result& out)
    {
        auto sender = ctx.open_sender(server);
        auto receiver = ctx.open_receiver();
        if (!sender || !receiver) {
            throw std::runtime_error("the context is stopping");
        }
        const uint64_t span = opt_.span != 0 ? opt_.span : out.file_blocks;
        out.started = out.ended = steady::now();
        const auto deadline = out.started + std::chrono::seconds(opt_.seconds);
        auto progress = out.started;
        auto looked = out.started;
        bool alive = true;
        while (true) {
            auto now = steady::now(); // one reading of the clock for every request and reply of a round
            const bool more = opt_.ops != 0 ? issued_ < opt_.ops : now < deadline;
            if (!more && waiting_.size() == 0) {
                return;
            }
            if (more) {
                size_t want = std::min<size_t>(opt_.depth - waiting_.size(), waiting_.room());
                if (opt_.ops != 0) {
                    want = std::min<size_t>(want, opt_.ops - issued_);
                }
                if (want != 0) {
                    issue(*sender, want, span, now);
                }
            }
            const auto views = receiver->take(256, std::chrono::milliseconds(10));
            now = steady::now();
            for (const mdp::received_view& m : views) {
                take(m, now, out);
            }
            receiver->release(views.size());
            ended(*sender, out);
            if (!views.empty()) {
                progress = now;
            }
            if (now - looked >= std::chrono::milliseconds(100)) { // the peer's record is not asked for after every call
                looked = now;
                const auto info = ctx.peer(server);
                alive = info && info->active;
            }
            if (ctx.failed() || server_restarted_ || !alive || now - progress > std::chrono::seconds(10)) {
                out.unanswered += waiting_.size();
                throw std::runtime_error(server_restarted_ ? "the server restarted" : "the server stopped answering");
            }
        }
    }

    const options& opt_;
    std::mt19937_64 random_;
    std::atomic<bool> server_restarted_{ false };
    outstanding waiting_;
    std::vector<outstanding::operation> staged_; // the requests of the slots being written
    uint64_t issued_ = 0;
};

void line(const char* name, const latencies& us, double seconds)
{
    const double iops = static_cast<double>(us.count()) / seconds;
    std::printf("%-6s %llu ops  %.0f IOPS  %.1f MiB/s  p50 %llu us  p99 %llu us\n",
                name,
                static_cast<unsigned long long>(us.count()),
                iops,
                iops * static_cast<double>(blockfile::block_bytes) / (1024.0 * 1024.0),
                static_cast<unsigned long long>(us.percentile(50)),
                static_cast<unsigned long long>(us.percentile(99)));
}

bool parse(int argc, char* argv[], options& opt)
{
    if (argc < 3) {
        return false;
    }
    opt.ip = argv[1];
    opt.port = argv[2];
    std::map<std::string, std::string> values;
    for (int i = 3; i < argc; i++) {
        const std::string flag = argv[i];
        if (flag == "--check") {
            opt.check = true;
        } else if (i + 1 < argc) {
            values[flag] = argv[++i];
        } else {
            return false;
        }
    }
    for (const auto& [flag, value] : values) {
        if (flag == "--local") {
            opt.local = value;
            continue;
        }
        const uint64_t n = std::stoull(value);
        if (flag == "--connections") {
            opt.connections = static_cast<unsigned>(n);
        } else if (flag == "--depth") {
            opt.depth = static_cast<unsigned>(n);
        } else if (flag == "--read-percent") {
            opt.read_percent = static_cast<unsigned>(n);
        } else if (flag == "--seconds") {
            opt.seconds = static_cast<unsigned>(n);
        } else if (flag == "--ops") {
            opt.ops = n;
        } else if (flag == "--span") {
            opt.span = n;
        } else if (flag == "--seed") {
            opt.seed = n;
        } else {
            return false;
        }
    }
    return opt.connections >= 1 && opt.connections <= 64 && opt.depth >= 1 && opt.depth <= 4096 && opt.read_percent <= 100;
}

} // namespace

int main(int argc, char* argv[])
{
    options opt;
    try {
        if (!parse(argc, argv, opt)) {
            std::fprintf(stderr,
                         "usage: %s <ip> <port> [--connections 1..64] [--depth 1..4096] [--read-percent 0..100] "
                         "[--seconds N | --ops N] [--span BLOCKS] [--seed N] [--check] [--local IP]\n",
                         argv[0]);
            return 2;
        }
    } catch (const std::exception&) {
        std::fprintf(stderr, "blockfile_client: not a number\n");
        return 2;
    }

    std::vector<result> results(opt.connections);
    std::latch ready(opt.connections);
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < opt.connections; i++) {
            threads.emplace_back([&opt, &ready, &results, i] {
                connection c(opt, i);
                c.run(ready, results[i]);
            });
        }
    }

    result all;
    bool first = true;
    for (result& r : results) {
        if (!r.error.empty() && r.error != all.error) {
            std::fprintf(stderr, "blockfile_client: %s\n", r.error.c_str());
            all.error = r.error;
        }
        all.reads.add(r.reads);
        all.writes.add(r.writes);
        all.confirmations += r.confirmations;
        all.error_replies += r.error_replies;
        all.unanswered += r.unanswered;
        all.never_written += r.never_written;
        all.wrong += r.wrong;
        if (r.file_blocks != 0) {
            all.started = first ? r.started : std::min(all.started, r.started);
            all.ended = first ? r.ended : std::max(all.ended, r.ended);
            all.file_blocks = r.file_blocks;
            first = false;
        }
    }
    if (all.file_blocks == 0) {
        return 1;
    }
    const double seconds = std::max(std::chrono::duration<double>(all.ended - all.started).count(), 1e-6);
    std::printf("%u connections x %u outstanding, %u %% reads, %.1f s, %llu blocks\n",
                opt.connections,
                opt.depth,
                opt.read_percent,
                seconds,
                static_cast<unsigned long long>(all.file_blocks));
    line("read", all.reads, seconds);
    line("write", all.writes, seconds);
    std::printf("write confirmations: %zu writes in %llu messages (%.1f each)\n",
                static_cast<size_t>(all.writes.count()),
                static_cast<unsigned long long>(all.confirmations),
                all.confirmations == 0 ? 0.0
                                       : static_cast<double>(all.writes.count()) / static_cast<double>(all.confirmations));
    std::printf("failed: %llu timeouts, %llu error replies\n",
                static_cast<unsigned long long>(all.unanswered),
                static_cast<unsigned long long>(all.error_replies));
    if (opt.check) {
        std::printf("checked: %llu blocks read, %llu never written, %llu wrong\n",
                    static_cast<unsigned long long>(all.reads.count()),
                    static_cast<unsigned long long>(all.never_written),
                    static_cast<unsigned long long>(all.wrong));
    }
    return all.error.empty() && all.unanswered == 0 && all.error_replies == 0 && all.wrong == 0 ? 0 : 1;
}
