// The command line, the threads and the report of the blockfile client (boilerplate; the MDP use is in client.cc).
//
//   blockfile_client IP PORT [--connections N] [--depth N] [--read-percent N] [--seconds N | --ops N]
//                    [--span BLOCKS] [--seed N] [--check] [--local IP]
//
// Each connection is a context of its own driven by a thread of its own. Exit status 1 when an operation failed or a checked
// block was wrong.
#include "client.h"

#include "protocol.h"

#include "cli.h"
#include "run.h"

#include <algorithm>
#include <cstdio>
#include <latch>
#include <string>
#include <thread>
#include <vector>

namespace {

using blockfile::latencies;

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

} // namespace

int main(int argc, char* argv[])
{
    CLI::App app{ "The load of the blockfile server: random 4 KiB reads and writes of its file, a fixed number outstanding on "
                  "each connection. Prints the operations a second, the data rate and the latency of reads and writes." };
    example::common_options common;
    common.add_to(app);
    blockfile::load_options opt;
    unsigned connections = 4;
    app.add_option("ip", opt.ip, "the server's address")->required();
    app.add_option("port", opt.port, "the server's port")->required();
    app.add_option("--connections", connections, "connections: a context, a UDP port and two threads each")
        ->check(CLI::Range(1, 64))
        ->capture_default_str();
    app.add_option("--depth", opt.depth, "requests outstanding on each connection")
        ->check(CLI::Range(1, 4096))
        ->capture_default_str();
    app.add_option("--read-percent", opt.read_percent, "share of the requests that are reads")
        ->check(CLI::Range(0, 100))
        ->capture_default_str();
    auto* seconds = app.add_option("--seconds", opt.seconds, "how long to run")->capture_default_str();
    app.add_option("--ops", opt.ops, "operations on each connection instead of a duration")->excludes(seconds);
    app.add_option("--span", opt.span, "use blocks 0 .. BLOCKS-1 instead of the whole file");
    app.add_option("--seed", opt.seed, "seed of the random choices (each connection adds its number)")->capture_default_str();
    app.add_flag("--check", opt.check, "every block read must hold what this client writes to that block number, or zeros");
    app.add_option("--local", opt.local, "address to send from (a second client of the same file is another address)")
        ->capture_default_str();
    if (const auto status = example::parse(app, argc, argv)) {
        return *status;
    }

    mdp::config cfg;
    common.apply(cfg);
    cfg.peer_heartbeat_timeout = std::chrono::seconds(3); // a server silent for 3 s is gone

    std::vector<blockfile::result> results(connections);
    std::latch ready(connections);
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < connections; i++) {
            threads.emplace_back([&, i] { blockfile::run_connection(cfg, opt, i, ready, results[i]); });
        }
    }

    blockfile::result all;
    bool first = true;
    for (blockfile::result& r : results) {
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
    const double seconds_run = std::max(std::chrono::duration<double>(all.ended - all.started).count(), 1e-6);
    std::printf("%u connections x %u outstanding, %u %% reads, %.1f s, %llu blocks\n",
                connections,
                opt.depth,
                opt.read_percent,
                seconds_run,
                static_cast<unsigned long long>(all.file_blocks));
    line("read", all.reads, seconds_run);
    line("write", all.writes, seconds_run);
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
