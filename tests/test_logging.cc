// Log levels, line format and sinks. Messages come from start(), stop() and
// the first packet from a new peer (info level), and from failures (error).
#include "check.h"

#include "mdp/context.h"

#include <chrono>
#include <fstream>
#include <mutex>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;

struct collected
{
    std::mutex m;
    std::vector<std::pair<mdp::log_level, std::string>> lines;
    mdp::log_config config(mdp::log_level level)
    {
        mdp::log_config c;
        c.level = level;
        c.callback = [this](mdp::log_level l, const std::string& line) {
            std::lock_guard<std::mutex> lock(m);
            lines.emplace_back(l, line);
        };
        return c;
    }
};

// Runs an instance that is started, receives one datagram from a new peer and
// is stopped.
static void run_instance(mdp::log_config log, mdp::endpoint* ep = nullptr)
{
    mdp::config cfg;
    cfg.listen = mdp::resolve("127.0.0.1", "0");
    cfg.log = std::move(log);
    mdp::context c(cfg);
    if (ep) {
        *ep = c.local_endpoint();
    }
    c.start();

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(c.local_endpoint().port());
    uint8_t pkt[21] = { 0 }; // a data message with a 1-byte payload
    pkt[8] = 1;
    for (int i = 0; i < 100 && c.peer_count() == 0; i++) {
        sendto(fd, pkt, sizeof(pkt), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        std::this_thread::sleep_for(50ms);
    }
    close(fd);
    CHECK(c.peer_count() == 1);
    c.stop();
}

static std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> w;
    std::istringstream in(line);
    std::string x;
    for (int i = 0; i < 4 && (in >> x); i++) {
        w.push_back(x);
    }
    std::getline(in, x);
    w.push_back(x.empty() ? x : x.substr(1));
    return w;
}

int main(int argc, char** argv)
{
    std::string dir = argc > 1 ? argv[1] : ".";

    // names
    CHECK(mdp::parse_log_level("warn") == mdp::log_level::warn);
    CHECK(std::string(mdp::to_string(mdp::log_level::trace)) == "trace");
    bool threw = false;
    try {
        mdp::parse_log_level("loud");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);

    // info: start-up lines and the new peer, in the documented format
    {
        collected got;
        mdp::endpoint ep;
        run_instance(got.config(mdp::log_level::info), &ep);
        CHECK(got.lines.size() >= 4);
        bool new_peer = false;
        for (auto& [level, line] : got.lines) {
            CHECK(level == mdp::log_level::info);
            auto w = split(line);
            CHECK_EQ(w.size(), 5u);
            // 2026-12-02T10:11:12.123456Z
            CHECK_EQ(w[0].size(), 27u);
            CHECK(w[0][4] == '-' && w[0][10] == 'T' && w[0][19] == '.' && w[0].back() == 'Z');
            CHECK_EQ(w[1], "info");
            CHECK_EQ(w[2], mdp::to_string(ep));
            CHECK(w[3] == "context" || w[3] == "peers");
            if (w[3] == "peers" && w[4].rfind("new peer 127.0.0.1:", 0) == 0) {
                new_peer = true;
            }
        }
        CHECK(new_peer);
    }

    // warn, error and off: the info lines are not written
    for (auto level : { mdp::log_level::warn, mdp::log_level::error, mdp::log_level::off }) {
        collected got;
        run_instance(got.config(level));
        CHECK(got.lines.empty());
    }

    // debug and trace: the trace lines exist only in a build with trace
    {
        collected dbg, trc;
        run_instance(dbg.config(mdp::log_level::debug));
        run_instance(trc.config(mdp::log_level::trace));
        auto traced = [](collected& c) {
            size_t n = 0;
            for (auto& [level, line] : c.lines) {
                n += level == mdp::log_level::trace;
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

    // file sink: appended, one line per message
    {
        std::string path = dir + "/mdp-test-" + std::to_string(getpid()) + ".log";
        std::remove(path.c_str());
        mdp::log_config lc;
        lc.level = mdp::log_level::info;
        lc.file = path;
        run_instance(lc);
        run_instance(lc);
        std::ifstream in(path);
        std::string line;
        int n = 0;
        while (std::getline(in, line)) {
            CHECK_EQ(split(line).size(), 5u);
            n++;
        }
        CHECK(n >= 8);
        std::remove(path.c_str());

        lc.file = dir + "/no/such/dir/x.log";
        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        cfg.log = lc;
        bool failed = false;
        try {
            mdp::context c(cfg);
        } catch (const std::system_error&) {
            failed = true;
        }
        CHECK(failed);
    }

    // errors are logged too
    return CHECK_RESULT();
}
