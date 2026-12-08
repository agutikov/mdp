// Log levels, line format and sinks. Messages come from start(), stop() and
// the first packet from a new peer (info level), and from failures (error).
#include "check.h"

#include "mdp/context.h"
#include "raw_packets.h"

#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <fstream>
#include <mutex>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

struct record
{
    spdlog::level::level_enum level;
    std::string logger;
    std::string payload;
};

// Keeps every message it is given.
class capture_sink : public spdlog::sinks::base_sink<std::mutex>
{
public:
    std::vector<record> take()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return records_;
    }

protected:
    void sink_it_(const spdlog::details::log_msg& m) override
    {
        records_.push_back({ m.level,
                             std::string(m.logger_name.data(), m.logger_name.size()),
                             std::string(m.payload.data(), m.payload.size()) });
    }
    void flush_() override {}

private:
    std::vector<record> records_;
};

static mdp::log_config config_for(const std::shared_ptr<capture_sink>& sink, spdlog::level::level_enum level)
{
    mdp::log_config c;
    c.level = level;
    c.logger = std::make_shared<spdlog::logger>("application", sink);
    c.logger->set_level(spdlog::level::trace);
    return c;
}

// Socket buffers every Linux host accepts (the stock net.core.rmem_max is 208 KiB):
// the instance warns when the kernel accepts less than configured.
constexpr size_t small_buffer = 128 * 1024;

static uint64_t sysctl_value(const char* path)
{
    std::ifstream f(path);
    uint64_t v = 0;
    f >> v;
    return v;
}

// Runs an instance that is started, receives a datagram from a new peer and
// is stopped. The port of the instance is anybody's to send to, and a datagram of the protocol from elsewhere makes a
// peer too (here from a second socket): what is expected is the peer of this socket, not a number of peers.
static void run_instance(mdp::log_config log, mdp::endpoint* ep = nullptr)
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.socket_receive_buffer = cfg.socket_send_buffer = small_buffer;
    cfg.log = std::move(log);
    mdp::context c(cfg);
    if (ep) {
        *ep = c.local_endpoint();
    }
    c.start();

    const mdp::buffer pkt = raw::datagram(0, 1, raw::filled(1, 0).cspan()); // a data message with a 1-byte payload
    raw::socket_to other(c.local_endpoint());
    raw::socket_to own(c.local_endpoint());
    const auto has_own_peer = [&] {
        for (const mdp::peer_info& p : c.peers()) {
            if (p.address.port() == own.port) {
                return true;
            }
        }
        return false;
    };
    for (int i = 0; i < 100 && !has_own_peer(); i++) {
        other.send(pkt.cspan());
        own.send(pkt.cspan());
        std::this_thread::sleep_for(50ms);
    }
    CHECK(has_own_peer());
    c.stop();
}

int main()
{

    // names
    CHECK(mdp::parse_log_level("warn") == spdlog::level::warn);
    CHECK(mdp::parse_log_level("warning") == spdlog::level::warn);
    CHECK(mdp::parse_log_level("off") == spdlog::level::off);
    CHECK(mdp::parse_log_level("trace") == spdlog::level::trace);
    CHECK(mdp::parse_log_level("critical") == spdlog::level::critical);
    bool threw = false;
    try {
        mdp::parse_log_level("loud");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    // info: start-up lines and the new peer, written under the instance name
    {
        auto sink = std::make_shared<capture_sink>();
        mdp::endpoint ep;
        run_instance(config_for(sink, spdlog::level::info), &ep);
        auto lines = sink->take();
        CHECK(lines.size() >= 4);
        bool new_peer = false;
        for (auto& r : lines) {
            CHECK(r.level == spdlog::level::info);
            CHECK_EQ(r.logger, mdp::to_string(ep));
            CHECK(r.payload.rfind("[context] ", 0) == 0 || r.payload.rfind("[peers] ", 0) == 0);
            if (r.payload.rfind("[peers] new peer 127.0.0.1:", 0) == 0) {
                new_peer = true;
            }
        }
        CHECK(new_peer);
    }

    // warn, error and off: the info lines are not written
    for (auto level : { spdlog::level::warn, spdlog::level::err, spdlog::level::off }) {
        auto sink = std::make_shared<capture_sink>();
        run_instance(config_for(sink, level));
        CHECK(sink->take().empty());
    }

    // debug and trace: the trace lines exist only in a build with trace
    {
        auto dbg = std::make_shared<capture_sink>();
        auto trc = std::make_shared<capture_sink>();
        run_instance(config_for(dbg, spdlog::level::debug));
        run_instance(config_for(trc, spdlog::level::trace));
        auto traced = [](const std::shared_ptr<capture_sink>& c) {
            size_t n = 0;
            for (auto& r : c->take()) {
                n += r.level == spdlog::level::trace;
            }
            return n;
        };
        CHECK_EQ(traced(dbg), 0u);
        if (mdp::trace_compiled()) {
            CHECK(traced(trc) >= 1);
        } else {
            CHECK_EQ(traced(trc), 0u);
        }
    }

    // two instances at once, one shared sink: lines carry distinct names, and
    // the application's own logger is neither renamed nor registered
    {
        auto sink = std::make_shared<capture_sink>();
        auto cfg = config_for(sink, spdlog::level::info);
        mdp::endpoint e1, e2;
        std::thread t1([&] { run_instance(cfg, &e1); });
        std::thread t2([&] { run_instance(cfg, &e2); });
        t1.join();
        t2.join();
        CHECK(mdp::to_string(e1) != mdp::to_string(e2));
        size_t n1 = 0, n2 = 0;
        for (auto& r : sink->take()) {
            n1 += r.logger == mdp::to_string(e1);
            n2 += r.logger == mdp::to_string(e2);
        }
        CHECK(n1 >= 4);
        CHECK(n2 >= 4);
        CHECK_EQ(cfg.logger->name(), std::string("application"));
        CHECK(spdlog::get(mdp::to_string(e1)) == nullptr);
        CHECK(spdlog::get("application") == nullptr);
        CHECK(spdlog::default_logger()->name() == spdlog::default_logger_raw()->name());
    }

    // without a logger the instance still starts and stops (stderr sink)
    {
        mdp::log_config lc;
        lc.level = spdlog::level::off;
        run_instance(lc);
    }

    // the sequence of levels for the scripted run: start-up and new peer, all info
    {
        auto sink = std::make_shared<capture_sink>();
        run_instance(config_for(sink, spdlog::level::debug));
        std::vector<spdlog::level::level_enum> levels;
        for (auto& r : sink->take()) {
            levels.push_back(r.level);
        }
        CHECK(levels.size() >= 4);
        for (auto l : levels) {
            CHECK(l == spdlog::level::info || l == spdlog::level::debug);
        }
    }

    // stale data from one peer (ids at or below its watermark): counted every time,
    // warned at the 1st and the 16th drop only
    {
        auto sink = std::make_shared<capture_sink>();
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        cfg.socket_receive_buffer = cfg.socket_send_buffer = small_buffer;
        cfg.log = config_for(sink, spdlog::level::warn);
        mdp::context c(cfg);
        c.start();
        raw::socket_to peer(c.local_endpoint());
        peer.send(raw::confirmation(100, {}, c.incarnation()).cspan());
        std::this_thread::sleep_for(200ms);
        mdp::buffer payload = raw::filled(8, 7);
        for (uint64_t id = 1; id <= 20; id++) {
            peer.send(raw::datagram(0, id, payload.cspan()).cspan());
        }
        for (int i = 0; i < 100 && c.stats_snapshot().counters.stale_dropped < 20; i++) {
            std::this_thread::sleep_for(20ms);
        }
        CHECK_EQ(c.stats_snapshot().counters.stale_dropped, uint64_t{ 20 });
        c.stop();
        size_t warned = 0;
        for (auto& r : sink->take()) {
            if (r.level == spdlog::level::warn) {
                warned++;
                CHECK(r.payload.find("stale datagrams from 127.0.0.1:") != std::string::npos);
                CHECK(r.payload.find("late retransmissions") != std::string::npos);
            }
        }
        CHECK_EQ(warned, size_t{ 2 });
    }

    // a peer that starts a new run (a greater incarnation): one warning; a confirmation of an older run
    // of it: counted, warned at the 1st drop only
    {
        auto sink = std::make_shared<capture_sink>();
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        cfg.socket_receive_buffer = cfg.socket_send_buffer = small_buffer;
        cfg.log = config_for(sink, spdlog::level::warn);
        mdp::context c(cfg);
        c.start();
        raw::socket_to peer(c.local_endpoint());
        const uint64_t inc = raw::peer_incarnation;
        peer.send(raw::confirmation(0, {}, 0, inc).cspan());
        std::this_thread::sleep_for(100ms);
        peer.send(raw::confirmation(0, {}, 0, inc + (uint64_t{ 1 } << mdp::wire::incarnation_pid_bits)).cspan());
        peer.send(raw::confirmation(0, {}, 0, inc).cspan());
        for (int i = 0; i < 100 && c.stats_snapshot().counters.stale_incarnation < 1; i++) {
            std::this_thread::sleep_for(20ms);
        }
        c.stop();
        CHECK_EQ(c.stats_snapshot().counters.peers_restarted, uint64_t{ 1 });
        size_t restart_warnings = 0, older_warnings = 0;
        for (auto& r : sink->take()) {
            if (r.level == spdlog::level::warn) {
                restart_warnings += r.payload.find("started a new run") != std::string::npos;
                older_warnings += r.payload.find("of an older run") != std::string::npos;
            }
        }
        CHECK_EQ(restart_warnings, size_t{ 1 });
        CHECK_EQ(older_warnings, size_t{ 1 });
    }

    // socket buffers: what the kernel accepted is in the statistics; less than
    // configured is warned once per buffer at construction, as much is not
    {
        const uint64_t rmem_max = sysctl_value("/proc/sys/net/core/rmem_max");
        const uint64_t wmem_max = sysctl_value("/proc/sys/net/core/wmem_max");
        const size_t big = size_t{ 1 } << 30; // the largest size the library asks for
        auto socket_warnings = [](capture_sink& sink) {
            std::vector<std::string> w;
            for (auto& r : sink.take()) {
                if (r.payload.rfind("[socket] ", 0) == 0) {
                    CHECK(r.level == spdlog::level::warn);
                    w.push_back(r.payload);
                }
            }
            return w;
        };
        {
            auto sink = std::make_shared<capture_sink>();
            mdp::config cfg;
            cfg.listen = mdp::resolve("127.0.0.1", "0");
            cfg.socket_receive_buffer = cfg.socket_send_buffer = big;
            cfg.log = config_for(sink, spdlog::level::warn);
            mdp::context c(cfg);
            auto st = c.stats_snapshot();
            auto w = socket_warnings(*sink);
            if (rmem_max > 0 && rmem_max < big && wmem_max > 0 && wmem_max < big) {
                // Linux: the request is capped at the sysctl
                CHECK_EQ(st.socket.socket_receive_buffer, rmem_max);
                CHECK_EQ(st.socket.socket_send_buffer, wmem_max);
                CHECK_EQ(w.size(), size_t{ 2 });
                CHECK(w.size() == 2 && w[0].find("receive buffer: 1073741824 bytes configured, the kernel accepted " +
                                                 std::to_string(rmem_max)) != std::string::npos);
                CHECK(w.size() == 2 && w[1].find("send buffer: 1073741824 bytes configured, the kernel accepted " +
                                                 std::to_string(wmem_max)) != std::string::npos);
            }
        }
        {
            auto sink = std::make_shared<capture_sink>();
            mdp::config cfg;
            cfg.listen = mdp::resolve("127.0.0.1", "0");
            cfg.socket_receive_buffer = cfg.socket_send_buffer = small_buffer;
            cfg.log = config_for(sink, spdlog::level::warn);
            mdp::context c(cfg);
            auto st = c.stats_snapshot();
            if (rmem_max >= small_buffer && wmem_max >= small_buffer) {
                CHECK_EQ(st.socket.socket_receive_buffer, uint64_t{ small_buffer });
                CHECK_EQ(st.socket.socket_send_buffer, uint64_t{ small_buffer });
                CHECK(socket_warnings(*sink).empty());
            }
        }
    }

    // what follows max_backoff_doublings: where a doubled duration counts as never, and the factor the warning
    // about a short reassembly_timeout names
    {
        auto warnings = [](const std::string& keys) {
            auto sink = std::make_shared<capture_sink>();
            mdp::config cfg = mdp::config::from_string(keys);
            cfg.listen = mdp::resolve("127.0.0.1", "0");
            cfg.socket_receive_buffer = cfg.socket_send_buffer = small_buffer;
            cfg.log = config_for(sink, spdlog::level::warn);
            const mdp::context c(cfg);
            std::string all;
            for (auto& r : sink->take()) {
                if (r.payload.rfind("[context] ", 0) == 0) {
                    all += r.payload + "\n";
                }
            }
            return all;
        };
        const std::string never = "packet_retransmission_timeout=10000000000s;reassembly_timeout=10000000000s";
        CHECK(warnings(never).find("[context] packet_retransmission_timeout: 49275000000ms and longer count as never") !=
              std::string::npos);
        CHECK(warnings(never + ";max_backoff_doublings=16")
                  .find("[context] packet_retransmission_timeout: 48120117ms and longer count as never") != std::string::npos);
        const std::string stalls = "reassembly_timeout=1000ms";
        CHECK(warnings(stalls).find(
                  "[context] reassembly_timeout (1000ms) is below 64 times packet_retransmission_timeout (200ms)") !=
              std::string::npos);
        CHECK(warnings(stalls + ";max_backoff_doublings=3")
                  .find("[context] reassembly_timeout (1000ms) is below 8 times packet_retransmission_timeout (200ms)") !=
              std::string::npos);
        CHECK_EQ(warnings(stalls + ";max_backoff_doublings=2"), std::string());
    }

    return CHECK_RESULT();
}
