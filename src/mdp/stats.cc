// Machine-readable forms of the statistics (mdp/stats.h).

#include "mdp/stats.h"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <ostream>
#include <string>

namespace mdp {

namespace {

// Cells of one CSV row, in the column order of stats_csv_writer::header().
// NOLINTNEXTLINE(readability-function-cognitive-complexity): one line per counter of the table
void csv_counters(std::string& row, const counters* c)
{
#define X(name, desc) row += c ? "," + std::to_string(c->name) : ",";
    MDP_COUNTERS(X)
#undef X
}

void csv_gauges(std::string& row, const gauges& g)
{
#define X(name, desc) row += "," + std::to_string(g.name);
    MDP_GAUGES(X)
#undef X
}

} // namespace

const char* to_string(record_kind kind)
{
    switch (kind) {
        case record_kind::confirmed:
            return "confirmed";
        case record_kind::timed_out:
            return "timed_out";
        case record_kind::peer_restarted:
            return "peer_restarted";
        case record_kind::refused_by_peer:
            return "refused_by_peer";
        case record_kind::datagram_exceeds_mtu:
            return "datagram_exceeds_mtu";
        case record_kind::received:
            return "received";
    }
    return "?";
}

std::string stats_to_json(const stats& s)
{
    // The structs of stats.h are aggregates; Glaze reflects their members in
    // declaration order, so the document follows the header and the schema
    // generated from it.
    std::string out;
    if (const auto ec = glz::write_json(s, out)) {
        return "{}"; // cannot happen for these types
    }
    return out;
}

struct stats_csv_writer::state
{
    std::ostream& out; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): the caller's stream outlives the writer
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    bool header_written = false;
    int64_t last_t_ms = -1;

    explicit state(std::ostream& o) : out(o) {}
};

stats_csv_writer::stats_csv_writer(std::ostream& out) : st_(std::make_unique<state>(out)) {}

stats_csv_writer::~stats_csv_writer() = default;

std::string stats_csv_writer::header()
{
    std::string h = "schema,t_ms,scope,peer,address";
#define X(name, desc) h += "," #name;
    MDP_COUNTERS(X)
    MDP_GAUGES(X)
    MDP_PEER_GAUGES(X)
    MDP_IO_COUNTERS(X)
    MDP_SOCKET_SIZES(X)
#undef X
    return h;
}

void stats_csv_writer::write(const stats& s)
{
    if (!st_->header_written) {
        st_->out << header() << '\n';
        st_->header_written = true;
    }
    auto t_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - st_->start).count();
    // Rows written within one millisecond keep their order: a row is never stamped with the time of the one before it.
    t_ms = std::max<int64_t>(t_ms, st_->last_t_ms + 1);
    st_->last_t_ms = t_ms;
    const std::string prefix = std::to_string(s.schema) + "," + std::to_string(t_ms);

    std::string row = prefix + ",instance,,";
    csv_counters(row, &s.counters);
    csv_gauges(row, s.gauges);
#define X(name, desc) row += ',';
    MDP_PEER_GAUGES(X)
#undef X
#define X(name, desc) row += "," + std::to_string(s.io.name);
    MDP_IO_COUNTERS(X)
#undef X
#define X(name, desc) row += "," + std::to_string(s.socket.name);
    MDP_SOCKET_SIZES(X)
#undef X
    st_->out << row << '\n';

    for (const auto& p : s.peers) {
        row = prefix + ",peer," + std::to_string(p.id) + "," + p.address;
        csv_counters(row, &p.counters);
        csv_gauges(row, p.gauges);
#define X(name, desc) row += "," + std::to_string(p.name);
        MDP_PEER_GAUGES(X)
#undef X
#define X(name, desc) row += ',';
        MDP_IO_COUNTERS(X)
        MDP_SOCKET_SIZES(X)
#undef X
        st_->out << row << '\n';
    }
    st_->out.flush();
}

} // namespace mdp
