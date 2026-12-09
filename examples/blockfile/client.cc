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

#include "mdp/context.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using steady = std::chrono::steady_clock;

struct options
{
    std::string ip;
    std::string port;
    std::string local = "0.0.0.0";
    unsigned connections = 4;
    unsigned depth = 32;
    unsigned read_percent = 70;
    unsigned seconds = 10;
    uint64_t ops = 0;  // per connection; 0: run for `seconds`
    uint64_t span = 0; // 0: the whole file
    uint64_t seed = 1;
    bool check = false;
};

struct result
{
    std::vector<uint32_t> read_us;
    std::vector<uint32_t> write_us;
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

class connection
{
public:
    connection(const options& opt, unsigned index) : opt_(opt), random_(opt.seed + index) {}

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
    struct operation
    {
        bool read = false;
        uint64_t block = 0;
        steady::time_point sent;
    };

    uint64_t ask_size(mdp::context& ctx, mdp::peer_id server)
    {
        blockfile::encode(message_.data(), { .kind = blockfile::type::info });
        send(ctx, server, blockfile::header_bytes);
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

    mdp::msg_id send(mdp::context& ctx, mdp::peer_id server, size_t length)
    {
        const mdp::sent_message sent = ctx.send(server, message_.cspan().first(length));
        if (sent.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("send: ") + mdp::to_string(sent.status));
        }
        return sent.id;
    }

    void issue(mdp::context& ctx, mdp::peer_id server, uint64_t span)
    {
        const bool read = random_() % 100 < opt_.read_percent;
        const uint64_t block = random_() % span;
        blockfile::encode(message_.data(), { .kind = read ? blockfile::type::read : blockfile::type::write, .arg = block });
        size_t length = blockfile::header_bytes;
        if (!read) {
            fill(message_.data() + length, pattern(block));
            length = blockfile::max_message;
        }
        const auto now = steady::now();
        outstanding_.emplace(send(ctx, server, length), operation{ .read = read, .block = block, .sent = now });
    }

    void complete(mdp::msg_id id, blockfile::status status, std::span<const std::byte> data, result& out)
    {
        const auto it = outstanding_.find(id);
        if (it == outstanding_.end()) {
            return;
        }
        const auto now = steady::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now - it->second.sent).count();
        if (status != blockfile::status::ok) {
            out.error_replies++;
        } else if (it->second.read) {
            out.read_us.push_back(static_cast<uint32_t>(us));
            if (opt_.check) {
                check(it->second.block, data, out);
            }
        } else {
            out.write_us.push_back(static_cast<uint32_t>(us));
        }
        out.ended = now;
        outstanding_.erase(it);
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

    void take(const mdp::received_message& m, result& out)
    {
        const std::span<const std::byte> bytes = m.payload.cspan();
        const auto h = blockfile::decode(bytes);
        if (!h) {
            return;
        }
        if (h->kind == blockfile::type::read_data) {
            complete(h->arg, h->result, bytes.subspan(blockfile::header_bytes), out);
        } else if (h->kind == blockfile::type::written) {
            out.confirmations += h->result == blockfile::status::ok ? 1 : 0;
            for (size_t i = 0; i < h->count; i++) {
                const size_t at = blockfile::header_bytes + i * blockfile::id_bytes;
                complete(blockfile::load<uint64_t>(bytes.data() + at), h->result, {}, out);
            }
        }
    }

    void load(mdp::context& ctx, mdp::peer_id server, result& out)
    {
        const uint64_t span = opt_.span != 0 ? opt_.span : out.file_blocks;
        out.started = out.ended = steady::now();
        const auto deadline = out.started + std::chrono::seconds(opt_.seconds);
        uint64_t issued = 0;
        auto progress = out.started;
        auto looked = out.started;
        bool alive = true;
        std::vector<mdp::received_message> batch;
        std::vector<mdp::event> events;
        while (true) {
            const bool more = opt_.ops != 0 ? issued < opt_.ops : steady::now() < deadline;
            if (!more && outstanding_.empty()) {
                return;
            }
            while (outstanding_.size() < opt_.depth && (opt_.ops != 0 ? issued < opt_.ops : more)) {
                issue(ctx, server, span);
                issued++;
            }
            batch.clear();
            ctx.receive(batch, 256, std::chrono::milliseconds(10));
            for (const auto& m : batch) {
                take(m, out);
            }
            events.clear();
            ctx.poll_events(events, 4096);
            for (const auto& e : events) {
                // a request that will not be answered
                if (e.type != mdp::event_type::delivered) {
                    out.unanswered += outstanding_.erase(e.id);
                }
            }
            const auto now = steady::now();
            if (!batch.empty()) {
                progress = now;
            }
            if (now - looked >= std::chrono::milliseconds(100)) { // the peer's record is not asked for after every call
                looked = now;
                const auto info = ctx.peer(server);
                alive = info && info->active;
            }
            if (ctx.failed() || server_restarted_ || !alive || now - progress > std::chrono::seconds(10)) {
                out.unanswered += outstanding_.size();
                throw std::runtime_error(server_restarted_ ? "the server restarted" : "the server stopped answering");
            }
        }
    }

    const options& opt_;
    std::mt19937_64 random_;
    std::atomic<bool> server_restarted_{ false };
    std::unordered_map<mdp::msg_id, operation> outstanding_;
    mdp::buffer message_{ blockfile::max_message };
};

void line(const char* name, std::vector<uint32_t>& us, double seconds)
{
    std::ranges::sort(us);
    const auto percentile = [&us](size_t p) { return us.empty() ? 0U : us[(us.size() - 1) * p / 100]; };
    const double iops = static_cast<double>(us.size()) / seconds;
    std::printf("%-6s %zu ops  %.0f IOPS  %.1f MiB/s  p50 %u us  p99 %u us\n",
                name,
                us.size(),
                iops,
                iops * static_cast<double>(blockfile::block_bytes) / (1024.0 * 1024.0),
                percentile(50),
                percentile(99));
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
        all.read_us.insert(all.read_us.end(), r.read_us.begin(), r.read_us.end());
        all.write_us.insert(all.write_us.end(), r.write_us.begin(), r.write_us.end());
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
    line("read", all.read_us, seconds);
    line("write", all.write_us, seconds);
    std::printf("write confirmations: %zu writes in %llu messages (%.1f each)\n",
                all.write_us.size(),
                static_cast<unsigned long long>(all.confirmations),
                all.confirmations == 0 ? 0.0
                                       : static_cast<double>(all.write_us.size()) / static_cast<double>(all.confirmations));
    std::printf("failed: %llu timeouts, %llu error replies\n",
                static_cast<unsigned long long>(all.unanswered),
                static_cast<unsigned long long>(all.error_replies));
    if (opt.check) {
        std::printf("checked: %zu blocks read, %llu never written, %llu wrong\n",
                    all.read_us.size(),
                    static_cast<unsigned long long>(all.never_written),
                    static_cast<unsigned long long>(all.wrong));
    }
    return all.error.empty() && all.unanswered == 0 && all.error_replies == 0 && all.wrong == 0 ? 0 : 1;
}
