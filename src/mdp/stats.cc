// Machine-readable forms of the statistics (mdp/stats.h).

#include "mdp/stats.h"

#include <chrono>
#include <cstdio>
#include <ostream>

namespace mdp {

namespace {

void json_string(std::string& out, const std::string& s)
{
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

void json_counters(std::string& out, const counters& c)
{
    out += '{';
    const char* sep = "";
#define X(name, desc)                                                                                                          \
    out += sep;                                                                                                                \
    out += "\"" #name "\":" + std::to_string(c.name);                                                                          \
    sep = ",";
    MDP_COUNTERS(X)
#undef X
    out += '}';
}

void json_gauges(std::string& out, const gauges& g)
{
    out += '{';
    const char* sep = "";
#define X(name, desc)                                                                                                          \
    out += sep;                                                                                                                \
    out += "\"" #name "\":" + std::to_string(g.name);                                                                          \
    sep = ",";
    MDP_GAUGES(X)
#undef X
    out += '}';
}

// Cells of one CSV row, in the column order of stats_csv_writer::header().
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

std::string stats_to_json(const stats& s)
{
    std::string out = "{\"schema\":" + std::to_string(s.schema);
    out += ",\"peer_count\":" + std::to_string(s.peer_count);
    out += ",\"counters\":";
    json_counters(out, s.counters);
    out += ",\"io\":{";
    const char* sep = "";
#define X(name, desc)                                                                                                          \
    out += sep;                                                                                                                \
    out += "\"" #name "\":" + std::to_string(s.io.name);                                                                       \
    sep = ",";
    MDP_IO_COUNTERS(X)
#undef X
    out += "},\"gauges\":";
    json_gauges(out, s.gauges);
    out += ",\"peers\":[";
    sep = "";
    for (const auto& p : s.peers) {
        out += sep;
        sep = ",";
        out += "{\"id\":" + std::to_string(p.id) + ",\"address\":";
        json_string(out, p.address);
        out += ",\"counters\":";
        json_counters(out, p.counters);
        out += ",\"gauges\":";
        json_gauges(out, p.gauges);
#define X(name, desc) out += ",\"" #name "\":" + std::to_string(p.name);
        MDP_PEER_GAUGES(X)
#undef X
        out += '}';
    }
    out += "]}";
    return out;
}

struct stats_csv_writer::state
{
    std::ostream& out;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    bool header_written = false;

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
    std::string prefix = std::to_string(s.schema) + "," + std::to_string(t_ms);

    std::string row = prefix + ",instance,,";
    csv_counters(row, &s.counters);
    csv_gauges(row, s.gauges);
#define X(name, desc) row += ",";
    MDP_PEER_GAUGES(X)
#undef X
#define X(name, desc) row += "," + std::to_string(s.io.name);
    MDP_IO_COUNTERS(X)
#undef X
    st_->out << row << '\n';

    for (const auto& p : s.peers) {
        row = prefix + ",peer," + std::to_string(p.id) + "," + p.address;
        csv_counters(row, &p.counters);
        csv_gauges(row, p.gauges);
#define X(name, desc) row += "," + std::to_string(p.name);
        MDP_PEER_GAUGES(X)
#undef X
#define X(name, desc) row += ",";
        MDP_IO_COUNTERS(X)
#undef X
        st_->out << row << '\n';
    }
    st_->out.flush();
}

} // namespace mdp
