#include "bench_common.h"

#include "cpu.h"
#include "stats_fields.h"

#include <CLI/CLI.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>

#include <time.h>

#include <unistd.h>

namespace bench {

int64_t now_ns()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- flags -----------------------------------------------------------------------------------------------------------

int64_t parse_duration_ns(const std::string& text)
{
    if (text.empty()) {
        throw std::invalid_argument("empty duration");
    }
    size_t used = 0;
    double v = std::stod(text, &used);
    std::string unit = text.substr(used);
    double scale = 1e9;
    if (unit == "ms") {
        scale = 1e6;
    } else if (unit == "us") {
        scale = 1e3;
    } else if (unit == "m") {
        scale = 60e9;
    } else if (!unit.empty() && unit != "s") {
        throw std::invalid_argument("bad duration '" + text + "'");
    }
    if (v < 0) {
        throw std::invalid_argument("negative duration '" + text + "'");
    }
    return static_cast<int64_t>(v * scale);
}

void split_endpoint(const std::string& text, std::string& host, std::string& port)
{
    auto colon = text.rfind(':');
    if (colon == std::string::npos) {
        host = "127.0.0.1";
        port = text;
    } else {
        host = colon == 0 ? "0.0.0.0" : text.substr(0, colon);
        port = text.substr(colon + 1);
    }
}

void add_common_options(CLI::App& app, options& o)
{
    app.add_option("--listen", o.listen, "Local HOST:PORT (port 0: the system chooses)")->capture_default_str();
    app.add_option(
        "--dest",
        o.dest,
        "HOST:PORT of the peer to send to (a bare port means this host); makes this process the sender or requester");
    app.add_option("--pattern", o.pattern, "uni or reqresp")->check(CLI::IsMember({ "uni", "reqresp" }))->capture_default_str();
    app.add_option("--profile", o.profile, "iops (64 B messages, 4096 requests open) or bulk (1 MiB, 4 open)")
        ->check(CLI::IsMember({ "iops", "bulk" }))
        ->capture_default_str();
    app.add_option("--size", o.size, "Message size in bytes (at least 56: the test header); default the profile's")
        ->transform(CLI::AsSizeValue(false));
    app.add_option(
        "--count", o.count, "Messages (requests) to send; the sender stops at whichever of --count and --duration comes first");
    app.add_option("--duration",
                   o.duration_text,
                   "Generation time (a sender with neither --count nor --duration runs 10 s); a receiver without "
                   "--expect-sources stops after it");
    app.add_option("--warmup", o.warmup_text, "Left out of the rates (needs a longer --duration)");
    app.add_option("--outstanding", o.outstanding, "reqresp: requests open at most; default the profile's");
    app.add_option("--rate", o.rate, "Messages per second (open loop); 0: not paced");
    app.add_option("--id", o.id, "Source number carried in the payloads; default the local port");
    app.add_option("--expect-sources",
                   o.expect_sources,
                   "Receiver: stop when this many sources announced their end and everything arrived");
    app.add_flag("--no-verify", o.no_verify, "Do not fill and check the payloads (the rates are then wire rates)");
    app.add_flag("--quiet", o.quiet, "Print nothing");
    app.add_flag("--hold", o.hold, "After the outputs are written print `holding` and wait for the standard input to close");
    app.add_option("--json", o.json, "Write the summary (the document of mdp_peer --json, with the statistics under stats)");
    app.add_option("--csv", o.csv, "Write the statistics series (the columns of the statistics schema)");
    app.add_option("--summary-csv", o.summary_csv, "Write the flat fields of the summary as one CSV row");
    app.add_option("--verdicts", o.verdicts, "Write the verdicts and their evidence (the document of mdp_peer --verdicts)");
    app.add_option("--drain-timeout", o.drain_timeout_text, "Longest wait for the end of the run after generation")
        ->capture_default_str();
    app.add_option("--linger", o.linger_text, "A receiver keeps answering this long after its last datagram or connection")
        ->capture_default_str();
    app.add_option("--request-timeout", o.request_timeout_text, "udp_mmsg reqresp: a request unanswered this long is lost")
        ->capture_default_str();
    app.add_option("--stats-interval", o.stats_interval_text, "Statistics series interval; default the profile's");
    app.add_option("--inject-corruption",
                   o.inject_corruption,
                   "Flip one bit of every Nth message after its checksum (a negative test: the receiver must fail integrity)");
    app.add_option("--cpu", o.cpu, "Pin the process to these CPUs");
    app.add_option("--work-ns",
                   o.work_ns,
                   "reqresp responder: CPU time in ns spent on each request before it is answered (a responder of known cost)");
    app.add_option(
        "--work-initial-ns", o.work_initial_ns, "--work-ns for the first --work-initial-for after the first request (a ramp)");
    app.add_option("--work-initial-for", o.work_initial_for_text, "How long --work-initial-ns lasts")->capture_default_str();
}

void finalize(options& o)
{
    const bool bulk = o.profile == "bulk";
    if (o.size == 0) {
        o.size = bulk ? 1024 * 1024 : 64;
    }
    if (o.size < payload::header_size || o.size > UINT32_MAX) {
        throw std::invalid_argument("--size must be from " + std::to_string(payload::header_size) + " bytes (the test header)");
    }
    if (o.outstanding == 0) {
        o.outstanding = bulk ? 4 : 4096;
    }
    o.verify = !o.no_verify;
    o.duration_ns = o.duration_text.empty() ? 0 : parse_duration_ns(o.duration_text);
    o.warmup_ns = o.warmup_text.empty() ? 0 : parse_duration_ns(o.warmup_text);
    o.drain_timeout_ns = parse_duration_ns(o.drain_timeout_text);
    o.linger_ns = parse_duration_ns(o.linger_text);
    o.work_initial_for_ns = parse_duration_ns(o.work_initial_for_text);
    o.request_timeout_ns = parse_duration_ns(o.request_timeout_text);
    o.stats_interval_ns =
        o.stats_interval_text.empty() ? (bulk ? 1'000'000'000 : 100'000'000) : parse_duration_ns(o.stats_interval_text);
    if (o.dest.size() > 1) {
        throw std::invalid_argument("one --dest: a baseline talks to one peer (one connection per pair)");
    }
    if (o.sends() && o.count == 0 && o.duration_ns == 0) {
        o.duration_ns = 10'000'000'000;
    }
    if (o.warmup_ns > 0 && o.sends() && o.duration_ns <= o.warmup_ns) {
        throw std::invalid_argument("--warmup needs a longer --duration");
    }
    if (o.expect_sources < 0 || o.rate < 0) {
        throw std::invalid_argument("negative --expect-sources or --rate");
    }
}

// ---- report ----------------------------------------------------------------------------------------------------------

static void put64(std::byte* p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = static_cast<std::byte>(v >> (8 * i));
    }
}

static uint64_t get64(const std::byte* p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        v |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
    }
    return v;
}

void put_report(std::span<std::byte> out, const report& r)
{
    put64(out.data(), report_magic);
    put64(out.data() + 8, r.good);
    put64(out.data() + 16, r.eos_seen);
    put64(out.data() + 24, r.bytes);
}

bool get_report(std::span<const std::byte> in, report& r)
{
    if (in.size() != report_body_size || get64(in.data()) != report_magic) {
        return false;
    }
    r.good = get64(in.data() + 8);
    r.eos_seen = get64(in.data() + 16);
    r.bytes = get64(in.data() + 24);
    return true;
}

// ---- account ---------------------------------------------------------------------------------------------------------

namespace {

std::string hex64(uint64_t v)
{
    char buf[20];
    snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
    return buf;
}

} // namespace

account::account(const options& o, std::string tool) : o_(o), tool_(std::move(tool)), size_(o.size), verifier_(o.verify) {}

void account::build(std::span<std::byte> buf, payload::kind k, uint64_t seq, uint64_t ref_seq, uint64_t ref_ts)
{
    payload::header h;
    h.k = k;
    h.src = id_;
    h.seq = seq;
    h.ref_seq = ref_seq;
    h.ref_ts = ref_ts;
    h.send_ts = static_cast<uint64_t>(now_ns());
    payload::build(buf, h, o_.verify);
    built_++;
    max_message_bytes_ = std::max<uint64_t>(max_message_bytes_, buf.size());
    if (o_.inject_corruption && o_.verify && k != payload::kind::eos && seq % o_.inject_corruption == 0) {
        buf[buf.size() - 1] ^= std::byte{ 1 }; // after the checksum was computed
    }
}

void account::sent_load(uint64_t bytes, bool request)
{
    tx_msgs_++;
    tx_bytes_ += bytes;
    app_sent_++;
    if (request) {
        requests_sent_++;
    }
}

void account::sent_response(uint64_t bytes)
{
    resp_msgs_++;
    resp_bytes_ += bytes;
    app_sent_++;
}

void account::sent_eos()
{
    eos_sent_++;
    app_sent_++;
}

account::rx_info account::received(peer::source_ref from, std::span<const std::byte> msg)
{
    rx_info r;
    const int64_t now = now_ns();
    rx_messages_++;
    max_message_bytes_ = std::max<uint64_t>(max_message_bytes_, msg.size());
    if (first_rx_ns_ == 0) {
        first_rx_ns_ = now;
    }
    last_rx_ns_ = now;
    r.v = verifier_.check(from, msg, r.h);
    if (r.v == peer::verdict::ok) {
        rx_ok_++;
        rx_bytes_ += msg.size();
        if (r.h.k == payload::kind::response) {
            responses_received_++;
            if (r.h.ref_ts > 0 && static_cast<uint64_t>(now) >= r.h.ref_ts) {
                rtt_.record(static_cast<uint64_t>(now) - r.h.ref_ts);
            }
        }
        if (r.h.send_ts > 0 && static_cast<uint64_t>(now) >= r.h.send_ts) {
            oneway_.record(static_cast<uint64_t>(now) - r.h.send_ts);
        }
        last_progress_ns_ = now;
    }
    return r;
}

void account::wire_tx_data(uint64_t bytes, uint64_t packets)
{
    tx_data_packets_ += packets;
    tx_data_bytes_ += bytes;
}

void account::wire_tx_report(uint64_t bytes)
{
    tx_report_packets_++;
    tx_report_bytes_ += bytes;
}

void account::wire_rx_data(uint64_t bytes, uint64_t packets)
{
    rx_data_packets_ += packets;
    rx_data_bytes_ += bytes;
}

void account::wire_rx_report(uint64_t bytes)
{
    rx_report_packets_++;
    rx_report_bytes_ += bytes;
}

void account::wire_rx_malformed(uint64_t bytes, bool short_header)
{
    rx_malformed_packets_++;
    rx_malformed_bytes_ += bytes;
    if (short_header) {
        malformed_short_++;
    }
}

report account::make_report(uint32_t src, int cls) const
{
    report r;
    auto streams = verifier_.streams();
    auto it = streams.find(peer::stream_key{ src, cls });
    if (it != streams.end()) {
        r.good = it->second.received;
        r.bytes = it->second.bytes;
        r.eos_seen = it->second.eos ? 1 : 0;
    } else if (!o_.verify) {
        auto t = verifier_.totals();
        r.good = t.ok;
        r.bytes = t.ok_bytes;
        r.eos_seen = t.eos_sources ? 1 : 0;
    }
    return r;
}

void account::apply_report(const report& r, uint64_t from)
{
    // What each peer got of what this process sent to it: the load, the responses and the end marker; the rest is lost. A
    // responder with several requesters hears from each of them, once about its own responses: the counts add over the peers (a
    // later report of a peer replaces its earlier one).
    reports_[from] = r;
    uint64_t good = 0, eos = 0;
    for (const auto& [peer, rep] : reports_) {
        good += rep.good;
        eos += rep.eos_seen;
    }
    const uint64_t confirmed = std::min<uint64_t>(app_sent_, good + eos);
    app_confirmed_ = confirmed;
    confirmed_load_ = std::min<uint64_t>(tx_msgs_, good);
    // Until every expected requester has reported, the others' responses are pending, not timed out: the counter never
    // goes down.
    app_timed_out_ = report_applied() ? app_sent_ - confirmed : 0;
}

bool account::report_applied() const
{
    // One report from the peer a sender talks to; from every expected requester for a responder.
    const uint64_t needed = o_.sends() ? 1 : std::max<uint64_t>(1, static_cast<uint64_t>(o_.expect_sources));
    return reports_.size() >= needed;
}

bool account::sources_complete() const
{
    return o_.expect_sources == 0 || verifier_.complete(static_cast<uint64_t>(o_.expect_sources));
}

uint64_t account::sources_ended() const
{
    return verifier_.totals().eos_sources;
}

void account::begin()
{
    run_start_ns_ = now_ns();
    start_snap_ = take_snapshot();
    next_sample_ns_ = run_start_ns_;
    next_csv_ns_ = run_start_ns_;
    csv_text_.clear();
    for (const char* c : stats_fields::csv_columns) {
        csv_text_ += csv_text_.empty() ? "" : ",";
        csv_text_ += c;
    }
    csv_text_ += "\n";
    gen_start_ns_ = run_start_ns_;
}

void account::generation_ended()
{
    gen_end_ns_ = now_ns();
    w1_ = take_snapshot();
}

account::snap account::take_snapshot() const
{
    snap s;
    s.taken = true;
    s.t = now_ns();
    s.tx_msgs = tx_msgs_;
    s.tx_bytes = tx_bytes_;
    s.resp_msgs = resp_msgs_;
    s.resp_bytes = resp_bytes_;
    s.rx_ok = rx_ok_;
    s.rx_bytes = rx_bytes_;
    s.tx_packets = tx_data_packets_ + tx_report_packets_;
    s.rx_packets = rx_data_packets_ + rx_report_packets_ + rx_malformed_packets_;
    auto c = peer::process_cpu_now();
    s.cpu_ns = c.user_ns + c.system_ns;
    return s;
}

namespace {
int64_t thread_cpu_ns()
{
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}
} // namespace

void account::spend_work()
{
    uint64_t ns = o_.work_ns;
    if (o_.work_initial_ns > 0) {
        const int64_t now = now_ns();
        if (work_first_ns_ == 0) {
            work_first_ns_ = now;
        }
        if (now - work_first_ns_ < o_.work_initial_for_ns) {
            ns = o_.work_initial_ns;
        }
    }
    if (ns == 0) {
        return;
    }
    const int64_t start = thread_cpu_ns();
    const int64_t end = start + static_cast<int64_t>(ns);
    int64_t t = start;
    while (t < end) {
        t = thread_cpu_ns();
    }
    work_requests_++;
    work_spent_ns_ += static_cast<uint64_t>(t - start); // what the thread's own CPU clock says was spent, the known answer
}

void account::sample_series()
{
    peer::sample s = series_.now(tx_msgs_ + resp_msgs_ + rx_ok_);
    s.incomplete_messages = gauge_incomplete_;
    s.reassembly_bytes = gauge_reassembly_;
    series_.push(s);
}

void account::tick(int64_t now)
{
    if (!w0_taken_) {
        int64_t at = 0;
        if (o_.sends()) {
            at = gen_start_ns_ + o_.warmup_ns;
        } else if (first_rx_ns_ > 0) {
            at = first_rx_ns_ + o_.warmup_ns;
        }
        if (at > 0 && now >= at) {
            w0_ = take_snapshot();
            w0_taken_ = true;
        }
    }
    const uint64_t progress = tx_msgs_ + resp_msgs_ + rx_ok_;
    if (progress >= next_sample_progress_ + series_.stride() || now >= next_sample_ns_) {
        sample_series();
        next_sample_progress_ = progress;
        next_sample_ns_ = now + series_.interval_ns();
    }
    if (!o_.csv.empty() && now >= next_csv_ns_) {
        write_csv_row(nullptr);
        next_csv_ns_ = now + o_.stats_interval_ns;
    }
}

// The counters, gauges, io and socket values of the statistics document, by name.
std::vector<std::pair<std::string, uint64_t>> account::stats_values(const finish_info* f) const
{
    std::vector<std::pair<std::string, uint64_t>> v;
    auto put = [&](const char* name, uint64_t value) { v.emplace_back(name, value); };
    const uint64_t tx_packets = tx_data_packets_ + tx_report_packets_, tx_bytes = tx_data_bytes_ + tx_report_bytes_;
    const uint64_t rx_packets = rx_data_packets_ + rx_report_packets_ + rx_malformed_packets_,
                   rx_bytes = rx_data_bytes_ + rx_report_bytes_ + rx_malformed_bytes_;
    put("tx_packets", tx_packets);
    put("tx_bytes", tx_bytes);
    put("tx_data_packets", tx_data_packets_);
    put("tx_data_bytes", tx_data_bytes_);
    put("tx_confirmation_packets", tx_report_packets_);
    put("tx_confirmation_bytes", tx_report_bytes_);
    put("rx_packets", rx_packets);
    put("rx_bytes", rx_bytes);
    put("rx_data_packets", rx_data_packets_);
    put("rx_data_bytes", rx_data_bytes_);
    put("rx_confirmation_packets", rx_report_packets_);
    put("rx_confirmation_bytes", rx_report_bytes_);
    put("rx_malformed_packets", rx_malformed_packets_);
    put("rx_malformed_bytes", rx_malformed_bytes_);
    put("malformed_short_header", malformed_short_);
    put("messages_sent", tx_data_packets_);
    put("messages_received", rx_data_packets_);
    put("messages_delivered", rx_messages_);
    put("messages_confirmed_received", app_confirmed_);
    put("messages_timed_out", app_timed_out_);
    put("reassemblies_expired", reassemblies_expired_);
    put("tx_decided_packets", tx_packets);
    put("tx_decided_bytes", tx_bytes);
    put("sendmmsg_calls", sendmmsg_calls_);
    put("sendmmsg_datagrams", sendmmsg_datagrams_);
    put("recvmmsg_calls", recvmmsg_calls_);
    put("recvmmsg_datagrams", recvmmsg_datagrams_);
    put("incomplete_messages", f ? f->incomplete_messages : gauge_incomplete_);
    put("reassembly_bytes", f ? f->reassembly_bytes : gauge_reassembly_);
    put("socket_receive_buffer", socket_receive_buffer_);
    put("socket_send_buffer", socket_send_buffer_);
    put("max_datagram_on_wire", max_datagram_on_wire_);
    return v;
}

void account::write_csv_row(const finish_info* f)
{
    auto values = stats_values(f);
    std::map<std::string, uint64_t> m(values.begin(), values.end());
    const std::set<std::string> instance_empty = { "peer", "address", "ccmid", "pccmid", "path_mtu", "mtu_refused" };
    const int64_t t_ms = (now_ns() - run_start_ns_) / 1'000'000;
    std::string row;
    for (const char* col : stats_fields::csv_columns) {
        std::string name = col, cell;
        if (name == "schema") {
            cell = std::to_string(stats_fields::schema_version);
        } else if (name == "t_ms") {
            cell = std::to_string(t_ms);
        } else if (name == "scope") {
            cell = "instance";
        } else if (instance_empty.count(name)) {
            cell = "";
        } else {
            auto it = m.find(name);
            cell = std::to_string(it == m.end() ? 0 : it->second);
        }
        row += row.empty() ? "" : ",";
        row += cell;
    }
    csv_text_ += row + "\n";
}

std::string account::stats_json(const finish_info& f) const
{
    auto values = stats_values(&f);
    std::map<std::string, uint64_t> m(values.begin(), values.end());
    auto object = [&](const char* const* names, size_t n) {
        std::string o = "{";
        for (size_t i = 0; i < n; i++) {
            auto it = m.find(names[i]);
            o += (i ? "," : "") + std::string("\"") + names[i] + "\":" + std::to_string(it == m.end() ? 0 : it->second);
        }
        return o + "}";
    };
    auto zeros = [](const char* const* names, size_t n, const char* const* keys, size_t nk) {
        std::string o = "{";
        for (size_t i = 0; i < n; i++) {
            o += (i ? "," : "") + std::string("\"") + names[i] + "\":{";
            for (size_t k = 0; k < nk; k++) {
                o += (k ? "," : "") + std::string("\"") + keys[k] + "\":0";
            }
            o += "}";
        }
        return o + "}";
    };
    namespace sf = stats_fields;
    static constexpr const char* latency_keys[] = { "count", "sum_ns", "p50_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns" };
    static constexpr const char* count_keys[] = { "count", "sum", "p50", "p95", "p99", "p999", "max" };
    std::string out = "{\"schema\":" + std::to_string(sf::schema_version) + ",\"peer_count\":0";
    out += ",\"counters\":" + object(sf::counters, std::size(sf::counters));
    out += ",\"io\":" + object(sf::io, std::size(sf::io));
    out += ",\"socket\":" + object(sf::socket, std::size(sf::socket));
    out += ",\"gauges\":" + object(sf::gauges, std::size(sf::gauges));
    out += ",\"latency_histograms\":false,\"latency\":" + zeros(sf::latency, std::size(sf::latency), latency_keys, 7);
    // recovery: the latency kinds, the count kinds and the scalars, each zero (a baseline has no retransmissions)
    std::string rec = "{";
    std::string a = zeros(sf::recovery_latency, std::size(sf::recovery_latency), latency_keys, 7);
    std::string b = zeros(sf::recovery_count, std::size(sf::recovery_count), count_keys, 7);
    rec += a.substr(1, a.size() - 2) + "," + b.substr(1, b.size() - 2);
    for (const char* s : sf::recovery_scalar) {
        rec += std::string(",\"") + s + "\":0";
    }
    rec += "}";
    out += ",\"recovery_histograms\":false,\"recovery\":" + rec;
    out += ",\"trace\":{\"capacity\":0,\"records\":0,\"overwritten\":0},\"peers\":[]}";
    return out;
}

// ---- the end ---------------------------------------------------------------------------------------------------------

int account::finish(const finish_info& f)
{
    drain_end_ns_ = now_ns();
    auto thr = peer::thread_cpu_now();
    sample_series();
    if (!o_.csv.empty()) {
        write_csv_row(&f);
    }

    peer::summary s;
    auto vt = verifier_.totals();
    auto streams = verifier_.streams();
    uint64_t missing = 0, ended = 0;
    std::set<uint32_t> sources;
    std::vector<peer::source_row> rows;
    for (const auto& [k, ss] : streams) {
        missing += ss.missing();
        ended += (ss.eos && k.cls == 0) ? 1 : 0;
        sources.insert(k.src);
        peer::source_row r;
        r.src = k.src;
        r.stream = k.cls == 0 ? "data" : "response";
        r.received = ss.received;
        r.bytes = ss.bytes;
        r.duplicates = ss.duplicates;
        r.missing = ss.missing();
        r.announced = ss.eos_count;
        r.ended = ss.eos;
        r.digest = hex64(ss.digest);
        rows.push_back(r);
    }
    if (!o_.verify) {
        ended = vt.eos_sources;
    }

    s.schema = MDP_PEER_SUMMARY_SCHEMA_VERSION;
    s.tool = tool_;
    s.profile = o_.profile;
    s.pattern = o_.pattern;
    s.role = o_.role();
    s.source_id = id_;
    s.listen = listen_;
    for (const auto& d : o_.dest) {
        s.destinations += (s.destinations.empty() ? "" : ",") + d + "@1";
    }
    s.size_spec = std::to_string(size_);
    char rate[40];
    snprintf(rate, sizeof(rate), "%gmsg/s", o_.rate);
    s.rate_spec = o_.rate > 0 ? rate : "max";
    s.mode = !o_.sends() ? "receive_only" : (o_.rate > 0 ? "open_loop" : "closed_loop");
    s.outstanding = o_.pattern == "reqresp" ? o_.outstanding : 0;
    s.verify = o_.verify;
    s.checksum = "off";
    s.library_config = f.settings;
    if (o_.work_ns > 0 || o_.work_initial_ns > 0) {
        char w[160];
        snprintf(w,
                 sizeof(w),
                 ";work_ns=%llu;work_initial_ns=%llu;work_initial_for_ns=%lld;work_requests=%llu;work_spent_ns=%llu",
                 static_cast<unsigned long long>(o_.work_ns),
                 static_cast<unsigned long long>(o_.work_initial_ns),
                 static_cast<long long>(o_.work_initial_for_ns),
                 static_cast<unsigned long long>(work_requests_),
                 static_cast<unsigned long long>(work_spent_ns_));
        s.library_config += w;
    }
    s.requested_duration_s = static_cast<double>(o_.duration_ns) / 1e9;
    s.requested_count = static_cast<uint64_t>(o_.count);
    s.warmup_s = w0_taken_ && w0_.t > start_snap_.t && o_.sends() ? static_cast<double>(w0_.t - start_snap_.t) / 1e9 : 0;
    const double t_run = static_cast<double>(drain_end_ns_ - run_start_ns_) / 1e9;
    s.run_s = t_run;
    s.generation_s = gen_end_ns_ > 0 ? static_cast<double>(gen_end_ns_ - gen_start_ns_) / 1e9 : t_run;
    s.drain_s = gen_end_ns_ > 0 ? static_cast<double>(drain_end_ns_ - gen_end_ns_) / 1e9 : 0;

    s.tx_messages = tx_msgs_;
    s.tx_payload_bytes = tx_bytes_;
    s.tx_confirmed = confirmed_load_;
    s.tx_timed_out = app_timed_out_;
    s.requests_sent = requests_sent_;
    s.responses_received = responses_received_;
    s.requests_timed_out = requests_timed_out_;
    s.late_responses = late_responses_;
    s.responses_sent = resp_msgs_;
    s.eos_sent = eos_sent_;
    s.rx_messages = rx_messages_;
    s.rx_verified = vt.ok;
    s.rx_verified_bytes = vt.ok_bytes;
    s.rx_mismatches = vt.mismatches;
    s.rx_mismatch_checksum = vt.mismatch_crc;
    s.rx_mismatch_other = vt.mismatch_other;
    s.rx_duplicates = vt.duplicates;
    s.rx_missing = missing;
    s.rx_sources = sources.size();
    s.rx_sources_ended = ended;
    s.delivered_digest = hex64(vt.digest);

    // The window of the rates, as mdp_peer takes it.
    snap a = w0_taken_ ? w0_ : start_snap_;
    snap b = w1_;
    if (!b.taken) {
        b = take_snapshot();
        const int64_t last = std::max(last_rx_ns_, last_progress_ns_);
        if (last > a.t) {
            b.t = last;
        }
        s.window_basis = o_.sends() ? "count" : "receive";
    } else {
        s.window_basis = o_.duration_ns > 0 ? "duration" : "count";
        if (o_.duration_ns == 0 && last_progress_ns_ > a.t) {
            b.t = last_progress_ns_; // a count-limited sender: the window ends at the last completion
        }
    }
    if (!a.taken) {
        a = b;
    }
    const double win = static_cast<double>(b.t - a.t) / 1e9;
    s.window_s = win > 0 ? win : 0;
    const uint64_t d_rx = b.rx_ok - a.rx_ok, d_rx_bytes = b.rx_bytes - a.rx_bytes;
    const uint64_t d_tx = b.tx_msgs - a.tx_msgs, d_tx_bytes = b.tx_bytes - a.tx_bytes;
    const bool from_rx = d_rx > 0 || d_tx == 0;
    const uint64_t msgs = from_rx ? d_rx : d_tx, bytes = from_rx ? d_rx_bytes : d_tx_bytes;
    s.rate_source = from_rx ? "rx_verified" : "tx_sent";
    if (win > 0) {
        s.msgs_per_s = static_cast<double>(msgs) / win;
        s.payload_gbytes_per_s = static_cast<double>(bytes) / win / 1e9;
        s.payload_gbit_per_s = s.payload_gbytes_per_s * 8;
        s.tx_packets_per_s = static_cast<double>(b.tx_packets - a.tx_packets) / win;
        s.rx_packets_per_s = static_cast<double>(b.rx_packets - a.rx_packets) / win;
        // A message is one send or one receive of the application: the load sent, the responses sent, the messages received.
        const uint64_t handled = d_tx + (b.resp_msgs - a.resp_msgs) + d_rx;
        const uint64_t handled_bytes = d_tx_bytes + (b.resp_bytes - a.resp_bytes) + d_rx_bytes;
        if (handled > 0) {
            s.cpu_ns_per_msg = static_cast<double>(b.cpu_ns - a.cpu_ns) / static_cast<double>(handled);
        }
        if (handled_bytes > 0) {
            s.cpu_ns_per_byte = static_cast<double>(b.cpu_ns - a.cpu_ns) / static_cast<double>(handled_bytes);
        }
    }
    const bool bulk = o_.profile == "bulk";
    s.primary_metric = bulk ? "payload_gbytes_per_s" : "messages_per_s";
    s.primary_value = bulk ? s.payload_gbytes_per_s : s.msgs_per_s;
    s.primary_unit = bulk ? "GB/s" : "msg/s";

    auto cpu = peer::process_cpu_now();
    s.cpu_user_s = static_cast<double>(cpu.user_ns) / 1e9;
    s.cpu_system_s = static_cast<double>(cpu.system_ns) / 1e9;
    s.cpu_threads_known = thr.known;
    s.cpu_recv_thread_s = thr.recv_s;
    s.cpu_send_thread_s = thr.send_s;
    s.cpu_app_threads_s = thr.app_s;

    auto fill = [](const mdp::histogram& h,
                   auto& count,
                   auto& mean,
                   auto& p50,
                   auto& p90,
                   auto& p95,
                   auto& p99,
                   auto& p999,
                   auto& max) {
        count = h.count();
        mean = h.mean() / 1e3;
        p50 = static_cast<double>(h.quantile(0.5)) / 1e3;
        p90 = static_cast<double>(h.quantile(0.9)) / 1e3;
        p95 = static_cast<double>(h.quantile(0.95)) / 1e3;
        p99 = static_cast<double>(h.quantile(0.99)) / 1e3;
        p999 = static_cast<double>(h.quantile(0.999)) / 1e3;
        max = static_cast<double>(h.max()) / 1e3;
    };
    fill(oneway_,
         s.oneway_count,
         s.oneway_us_mean,
         s.oneway_us_p50,
         s.oneway_us_p90,
         s.oneway_us_p95,
         s.oneway_us_p99,
         s.oneway_us_p999,
         s.oneway_us_max);
    fill(rtt_, s.rtt_count, s.rtt_us_mean, s.rtt_us_p50, s.rtt_us_p90, s.rtt_us_p95, s.rtt_us_p99, s.rtt_us_p999, s.rtt_us_max);
    s.drain_completed = f.drain_completed && f.transport_quiet;

    peer::run_evidence ev;
    ev.role = s.role;
    ev.verify = o_.verify;
    ev.receives_load = s.role != "sender";
    ev.completion_defined = o_.sends() || o_.expect_sources > 0;
    ev.expect_sources = static_cast<uint64_t>(o_.expect_sources);
    ev.expected_sources_met = sources_complete();
    ev.rx_messages = rx_messages_;
    ev.rx_verified = vt.ok;
    ev.rx_mismatches = vt.mismatches;
    ev.rx_duplicates = vt.duplicates;
    ev.rx_control = vt.eos_sources;
    ev.rx_missing = missing;
    ev.app_sent = app_sent_;
    ev.app_confirmed = app_confirmed_;
    ev.app_timed_out = app_timed_out_;
    ev.outstanding_at_stop = f.outstanding_at_stop;
    ev.requests_sent = requests_sent_;
    ev.responses_received = responses_received_;
    ev.lib_messages_delivered = rx_messages_;
    ev.lib_confirmed_received = app_confirmed_;
    ev.lib_timed_out = app_timed_out_;
    ev.drain_completed = f.drain_completed;
    ev.library_quiet = f.transport_quiet;
    ev.drain_incomplete_messages = f.incomplete_messages;
    ev.drain_reassembly_bytes = f.reassembly_bytes;
    ev.library_failed = !f.errors.empty();
    ev.library_errors = f.errors;
    ev.limit_reassembly_bytes = f.limit_reassembly_bytes;
    ev.limit_incomplete_messages = f.limit_incomplete_messages;
    ev.message_bytes_max = max_message_bytes_;
    ev.rss_slack_bytes = uint64_t{ 16 } * 1024 * 1024 + 4 * ev.message_bytes_max;
    const uint64_t load_messages = tx_msgs_ + vt.ok;
    ev.message_bytes_mean = load_messages ? (tx_bytes_ + vt.ok_bytes) / load_messages : 0;
    ev.clock_step_limit_ns = 50'000'000;
    ev.rss_available = series_.rss_available();
    ev.series = series_.samples();
    peer::verdict_document verdicts = peer::evaluate(ev);
    s.failure = peer::failure_text(verdicts);
    s.exit_status = static_cast<uint64_t>(peer::exit_status_of(verdicts));
    s.verification_clean = o_.verify && verdicts.verdicts.integrity.status != "fail" &&
                           verdicts.verdicts.unique_delivery.status != "fail" &&
                           verdicts.verdicts.loss_accounting.status != "fail";
    s.primary_label = from_rx && o_.verify && s.verification_clean && s.drain_completed && s.exit_status == 0 &&
                              verdicts.eligible && !f.wire_rate_only
                          ? "goodput"
                          : "wire rate";

    if (!o_.verdicts.empty()) {
        std::ofstream out(o_.verdicts);
        out << peer::write_verdicts(verdicts) << "\n";
    }
    if (!o_.json.empty()) {
        std::ofstream out(o_.json);
        out << peer::summary_to_json(s, rows, stats_json(f)) << "\n";
    }
    if (!o_.summary_csv.empty()) {
        std::ofstream out(o_.summary_csv);
        out << peer::summary_csv_header() << "\n" << peer::summary_csv_row(s) << "\n";
    }
    if (!o_.csv.empty()) {
        std::ofstream out(o_.csv);
        out << csv_text_;
    }
    if (!o_.quiet) {
        printf("%s %s %s, size %llu, profile %s: %s = %.6g %s (%s, counted from %s) over %.3f s\n",
               tool_.c_str(),
               s.role.c_str(),
               s.pattern.c_str(),
               static_cast<unsigned long long>(size_),
               s.profile.c_str(),
               s.primary_metric.c_str(),
               s.primary_value,
               s.primary_unit.c_str(),
               s.primary_label.c_str(),
               s.rate_source.c_str(),
               s.window_s);
        printf("  sent %llu (confirmed %llu, lost %llu)  received %llu verified %llu  mismatches %llu duplicates %llu missing "
               "%llu\n",
               static_cast<unsigned long long>(s.tx_messages),
               static_cast<unsigned long long>(s.tx_confirmed),
               static_cast<unsigned long long>(s.tx_timed_out),
               static_cast<unsigned long long>(s.rx_messages),
               static_cast<unsigned long long>(s.rx_verified),
               static_cast<unsigned long long>(s.rx_mismatches),
               static_cast<unsigned long long>(s.rx_duplicates),
               static_cast<unsigned long long>(s.rx_missing));
        printf("  verdicts: %s\n", peer::verdict_line(verdicts).c_str());
        if (!s.failure.empty()) {
            printf("  FAILED: %s\n", s.failure.c_str());
        }
        fflush(stdout);
    } else if (!s.failure.empty()) {
        fprintf(stderr, "%s: %s\n", tool_.c_str(), s.failure.c_str());
    }
    if (o_.hold) {
        // A driver that samples this process from outside reads its last figures now, then closes the standard input.
        printf("holding\n");
        fflush(stdout);
        char c;
        while (::read(0, &c, 1) > 0) {
        }
    }
    return static_cast<int>(s.exit_status);
}

} // namespace bench
