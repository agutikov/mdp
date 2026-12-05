#include "runner.h"

#include "cpu.h"
#include "mdp/buffer.h"
#include "mdp/config.h"
#include "mdp/context.h"
#include "mdp/filter.h"
#include "mdp/histogram.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
#include "options.h"
#include "payload.h"
#include "say.h"
#include "series.h"
#include "state_printer.h"
#include "summary.h"
#include "units.h"
#include "verdicts.h"
#include "verifier.h"

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peer {

namespace {

using steady = std::chrono::steady_clock;

// What the profiles set when the command line does not.
constexpr int64_t bulk_stats_interval_ns = ns_per_s;
constexpr int64_t iops_stats_interval_ns = 100 * ns_per_ms;
constexpr int64_t default_duration_ns = 10 * ns_per_s;
constexpr int bulk_outstanding = 4;
constexpr int iops_outstanding = 4096;

// The threads of the application.
constexpr size_t events_per_poll = 4096;
constexpr size_t messages_per_receive = 256;
constexpr std::chrono::milliseconds idle_wait{ 2 };      // a turn of a loop that found nothing to do
constexpr std::chrono::milliseconds linger_step{ 5 };    // a turn of the wait after the drain
constexpr std::chrono::milliseconds stop_budget{ 2000 }; // each part of the library's stop sequence
constexpr int64_t interrupted_drain_ns = 2 * ns_per_s;   // what is left of a drain once the user interrupts
constexpr int64_t gauge_sample_ns = 20 * ns_per_ms;      // between two looks at the gauges that have a peak

// Open loop: a wait longer than this is slept, but for a margin; a message that leaves this late is counted.
constexpr int64_t shortest_sleep_ns = 300 * ns_per_us;
constexpr int64_t sleep_margin_ns = 150 * ns_per_us;
constexpr int64_t late_send_ns = ns_per_ms;

constexpr uint64_t mismatches_logged = 10;                   // verification failures that are logged one by one
constexpr uint64_t answer_seed_salt = 0x9e3779b97f4a7c15ULL; // separates the answer sizes' draws from the load's
constexpr uint64_t rss_slack_base = 16 * bytes_per_mib;      // of the memory verdict, beside four messages

// The percentiles a histogram is reported at.
constexpr double p50_rank = 0.5;
constexpr double p90_rank = 0.9;
constexpr double p95_rank = 0.95;
constexpr double p99_rank = 0.99;
constexpr double p999_rank = 0.999;

int64_t now_ns()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(steady::now().time_since_epoch()).count();
}

std::atomic<bool> g_interrupted{ false };

void on_signal(int /*signal*/)
{
    g_interrupted = true;
}

std::string hex64(uint64_t v)
{
    return std::format("{:016x}", v);
}

const char* pattern_name(pattern p)
{
    switch (p) {
        case pattern::uni:
            return "uni";
        case pattern::bi:
            return "bi";
        case pattern::reqresp:
            break;
    }
    return "reqresp";
}

// False, with `path` named on standard error, when something did not get from the closed stream into its file.
bool report_written(const std::ofstream& f, const std::string& path)
{
    if (f) {
        return true;
    }
    say(stderr, "mdp_peer: cannot write {}\n", path);
    return false;
}

bool write_results(const std::string& path, const std::string& text)
{
    std::ofstream f(path);
    f << text;
    f.close(); // also fails for a file that was never opened
    return report_written(f, path);
}

// What the counters said at one moment.
struct snap
{
    bool taken = false;
    int64_t t = 0;
    uint64_t tx_msgs = 0, tx_bytes = 0, resp_msgs = 0, resp_bytes = 0, tx_conf = 0, tx_conf_bytes = 0, rx_ok = 0, rx_bytes = 0;
    uint64_t lib_tx_packets = 0, lib_rx_packets = 0;
    uint64_t cpu_ns = 0;
};

struct destination_state
{
    std::string name;
    mdp::peer_id peer = 0;
    double weight = 1;
    double credit = 0;
    uint64_t seq = 0; // load messages sent
};

struct record
{
    int64_t sent_ns = 0;
    int64_t intended_ns = 0; // open loop: the time the message should have been sent (0: none)
    payload::kind k = payload::kind::data;
    uint64_t seq = 0;
    uint64_t size = 0;
};

// What the streams of the verifier add up to.
struct stream_counts
{
    uint64_t missing = 0;
    uint64_t ended = 0; // load streams that announced their end (without verification: sources that did)
    uint64_t sources = 0;
};

struct response_job
{
    mdp::peer_id peer = 0;
    uint64_t ref_seq = 0, ref_ts = 0;
    size_t size = 0;
};

class runner
{
public:
    // NOLINTNEXTLINE(bugprone-random-generator-seed): answer_rng_ is seeded from --seed before it is used
    explicit runner(const options& o) : opt_(o), verifier_(o.verify) {}

    void bind_context();
    int run();

private:
    // setup
    void setup();
    void derive_pace(bool bulk);
    void configure_library(bool sender);
    void derive_answer_sizes();
    void install_faults();
    void connect_destinations();
    void open_series();
    void announce_start() const;
    void start_threads();
    // the phases of a run
    void await_load_end();
    void drain();
    void stop_library_and_threads();
    // threads
    void generate();
    std::optional<int64_t> await_due(int64_t t0, int64_t now, int64_t n, double interval_ns) const;
    bool await_room(int64_t t0);
    destination_state& next_destination(double total_weight);
    bool send_load(destination_state& d, size_t size, int64_t intended, mdp::buffer& scratch);
    void announce_end(mdp::buffer& scratch);
    void receive_loop();
    void event_loop();
    // handling
    void on_message(const mdp::received_message& m);
    void on_event(const mdp::event& e);
    void flush_jobs();
    bool send_one(mdp::peer_id peer,
                  payload::header h,
                  size_t size,
                  mdp::buffer& scratch,
                  bool is_load,
                  int64_t intended_ns = 0);
    void track(mdp::peer_id peer, mdp::msg_id id, const record& r);
    void handle_terminal(mdp::peer_id peer, const record& r, mdp::event_type type);
    void complete_one();
    size_t pending() const;
    // bookkeeping
    snap take_snapshot();
    void maybe_begin_window(int64_t now);
    void tick(int64_t now, bool force);
    void sample_series(bool force);
    void note_size(uint64_t bytes);
    void fail(const std::string& why);
    // end
    void finish();
    summary build_summary(const mdp::stats& st, std::vector<source_row>& rows, verdict_document& verdicts);
    stream_counts describe_streams(const verifier_totals& vt, std::vector<source_row>& rows) const;
    void describe_run(summary& s) const;
    void count_messages(summary& s, const verifier_totals& vt, const stream_counts& n) const;
    bool measure_rates(summary& s);
    void measure_costs(summary& s) const;
    void measure_recovery(summary& s, const mdp::stats& st) const;
    run_evidence gather_evidence(const summary& s, const mdp::stats& st, const verifier_totals& vt, uint64_t missing_messages);
    bool write_documents(const summary& s,
                         const std::vector<source_row>& rows,
                         const verdict_document& verdicts,
                         const mdp::stats& st) const;
    void print_summary(const summary& s, const verdict_document& verdicts) const;

    options opt_;
    std::shared_ptr<spdlog::logger> log_;

    // derived settings
    size_spec sizes_ = size_spec::parse("64");
    std::optional<size_spec> answer_sizes_; // --answer-size; none: an answer is as large as its request
    std::mt19937_64 answer_rng_;            // the receive thread only
    double rate_msgs_ = 0;                  // 0: not paced
    int64_t outstanding_ = 0;
    int64_t stats_interval_ns_ = 0;
    int64_t duration_ns_ = 0;
    bool have_duration_ = false;
    int64_t count_ = 0;
    bool have_count_ = false;
    int64_t warmup_ns_ = 0;
    bool verify_ = true;
    uint32_t id_ = 0;
    mdp::config cfg_;
    std::unique_ptr<mdp::loss_filter> filter_;
    std::unique_ptr<mdp::context> ctx_;
    std::vector<destination_state> dests_;

    verifier verifier_;
    state_printer printer_;

    // threads and flags
    std::thread gen_thread_, rx_thread_, evt_thread_;
    std::atomic<bool> gen_done_{ false }, stop_gen_{ false }, stop_rx_{ false }, stop_evt_{ false };
    std::atomic<bool> failed_{ false };
    std::mutex fail_m_;
    std::vector<std::string> failures_;

    // in flight
    std::atomic<int64_t> inflight_{ 0 };
    std::mutex inflight_m_;
    std::condition_variable inflight_cv_;
    mutable std::mutex tm_;
    std::map<mdp::peer_id, std::unordered_map<mdp::msg_id, record>> pending_;
    std::map<mdp::peer_id, std::unordered_map<mdp::msg_id, mdp::event_type>> early_;
    size_t pending_count_ = 0;
    // Requests sent and not answered, with their intended send time (0 in a closed loop).
    std::map<std::pair<mdp::peer_id, uint64_t>, int64_t> req_open_;
    std::deque<response_job> jobs_;
    mutable std::mutex jobs_m_;
    std::map<mdp::peer_id, uint64_t> resp_seq_;
    mdp::buffer answer_scratch_; // the answer being built (flush_jobs: the receive thread only)

    // counters (atomics: written by one thread, read by others)
    std::atomic<uint64_t> tx_msgs_{ 0 }, tx_bytes_{ 0 }, tx_conf_{ 0 }, tx_conf_bytes_{ 0 }, tx_delivered_{ 0 },
        tx_timed_out_{ 0 };
    std::atomic<uint64_t> tx_delivery_timed_out_{ 0 }, tx_peer_restarted_{ 0 }, tx_refused_{ 0 }, queue_full_retries_{ 0 },
        late_sends_{ 0 };
    std::atomic<uint64_t> lag_max_ns_{ 0 };
    std::atomic<uint64_t> requests_sent_{ 0 }, responses_received_{ 0 }, requests_timed_out_{ 0 }, late_responses_{ 0 },
        responses_sent_{ 0 }, response_bytes_{ 0 }, eos_sent_{ 0 };
    std::atomic<uint64_t> rx_messages_{ 0 }, rx_ok_{ 0 }, rx_bytes_{ 0 };
    std::atomic<int64_t> last_rx_ns_{ 0 }, last_tx_conf_ns_{ 0 }, first_rx_ns_{ 0 };
    std::atomic<uint64_t> reassembly_peak_{ 0 };
    // What the verdicts rest on: every message the application sent and every confirmation it saw, the largest
    // message, the series of memory and clock samples, the library's gauges at the end of the drain.
    std::atomic<uint64_t> app_sent_{ 0 }, app_confirmed_{ 0 }, max_message_bytes_{ 0 };
    series_recorder series_;
    std::mutex series_m_;
    std::atomic<uint64_t> series_next_progress_{ 0 };
    std::atomic<int64_t> series_next_ns_{ 0 };
    mdp::stats drain_stats_;
    std::atomic<int64_t> slow_completion_ns_{
        0
    }; // reqresp: latest completion of a request that took a retransmission timeout or more
    mdp::histogram confirm_hist_, oneway_hist_, rtt_hist_, confirm_intended_hist_, rtt_intended_hist_;
    uint64_t mismatch_logged_ = 0;

    // window
    snap start_snap_, w0_, w1_;
    std::atomic<bool> w0_taken_{ false };
    std::mutex snap_m_;
    int64_t run_start_ns_ = 0, gen_start_ns_ = 0, gen_end_ns_ = 0, drain_end_ns_ = 0;
    std::atomic<int64_t> warm_at_ns_{ 0 }; // 0: not known yet

    // reporting
    std::ofstream csv_;
    std::unique_ptr<mdp::stats_csv_writer> csv_writer_;
    int64_t next_tick_ns_ = 0, next_print_ns_ = 0, next_sample_ns_ = 0;
    thread_cpu threads_at_end_;
    bool drain_completed_ = false;
    bool library_quiet_ = false;
};

void runner::fail(const std::string& why)
{
    std::scoped_lock lock(fail_m_);
    failures_.push_back(why);
    failed_ = true;
}

// How fast the load goes: the rate, or the bound on what is in flight.
void runner::derive_pace(bool bulk)
{
    const rate_spec rate = rate_spec::parse(opt_.rate_text.empty() ? "max" : opt_.rate_text);
    std::optional<rate_spec> ref;
    if (!opt_.reference_text.empty()) {
        ref = rate_spec::parse(opt_.reference_text);
    }
    rate_msgs_ = rate.messages_per_second(sizes_.mean(), ref ? &*ref : nullptr);
    if (rate_msgs_ > 0) {
        outstanding_ = opt_.outstanding.value_or(0);
    } else if (opt_.outstanding) {
        outstanding_ = *opt_.outstanding;
    } else if (bulk) {
        outstanding_ = bulk_outstanding;
    } else {
        outstanding_ = iops_outstanding;
    }
}

// The configuration of the library: --config, then the flags; the sizes of the load must fit it.
void runner::configure_library(bool sender)
{
    std::string text = opt_.config_text;
    std::ranges::replace(text, ',', ';');
    cfg_ = mdp::config::from_string(text);
    const auto mentioned = [&](const char* key) { return text.contains(key); };
    if (!opt_.log_level.empty()) {
        cfg_.log.level = mdp::parse_log_level(opt_.log_level);
    }
    if (opt_.sockbuf) {
        cfg_.socket_receive_buffer = cfg_.socket_send_buffer = *opt_.sockbuf;
    }
    if (opt_.cpu_receiver >= 0) {
        cfg_.receiver_cpu = opt_.cpu_receiver;
    }
    if (opt_.cpu_sender >= 0) {
        cfg_.sender_cpu = opt_.cpu_sender;
    }
    if (opt_.block_size) {
        if (mentioned("block_size")) {
            throw std::invalid_argument("--block-size and --config block_size both given");
        }
        cfg_.block_size = *opt_.block_size;
    }
    if (!mdp::valid_block_size(cfg_.block_size)) {
        throw std::invalid_argument("block size " + std::to_string(cfg_.block_size) + " is not 1KiB, 4KiB or 8KiB");
    }
    // The largest message follows from the block size (config max_message_size, 0: the most it allows).
    const size_t message_limit = cfg_.message_size_limit();
    if (message_limit > mdp::max_message_size_for(cfg_.block_size)) {
        throw std::invalid_argument("max_message_size " + std::to_string(message_limit) + " is above the " +
                                    std::to_string(mdp::max_message_size_for(cfg_.block_size)) + " that block size " +
                                    std::to_string(cfg_.block_size) + " allows");
    }
    if (sender && sizes_.max() > message_limit) {
        throw std::invalid_argument("--size has messages of " + std::to_string(sizes_.max()) +
                                    " bytes, above max_message_size " + std::to_string(message_limit) + " (block size " +
                                    std::to_string(cfg_.block_size) + " carries at most " +
                                    std::to_string(mdp::max_message_size_for(cfg_.block_size)) + ")");
    }
}

// --answer-size, held to what the configured library carries.
void runner::derive_answer_sizes()
{
    if (opt_.answer_size_text.empty()) {
        return;
    }
    const size_t message_limit = cfg_.message_size_limit();
    answer_sizes_ = size_spec::parse(opt_.answer_size_text);
    answer_rng_.seed(opt_.seed ^ answer_seed_salt);
    if (answer_sizes_->min() < payload::header_size) {
        throw std::invalid_argument("--answer-size: a message carries a " + std::to_string(payload::header_size) +
                                    "-byte test header, so the smallest size is " + std::to_string(payload::header_size));
    }
    if (answer_sizes_->max() > message_limit) {
        throw std::invalid_argument("--answer-size has messages of " + std::to_string(answer_sizes_->max()) +
                                    " bytes, above max_message_size " + std::to_string(message_limit) + " (block size " +
                                    std::to_string(cfg_.block_size) + " carries at most " +
                                    std::to_string(mdp::max_message_size_for(cfg_.block_size)) + ")");
    }
}

// The packet filter the fault flags ask for.
void runner::install_faults()
{
    if (opt_.drop_rate > 0 || opt_.dup_rate > 0 || opt_.reorder_rate > 0 || opt_.corrupt_rate > 0 || !opt_.script.empty() ||
        opt_.outage_ns > 0) {
        mdp::loss_filter_config fc;
        fc.tx_script = opt_.script;
        fc.tx_outage = std::chrono::microseconds(opt_.outage_ns / ns_per_us);
        fc.seed = opt_.seed;
        fc.tx_drop = opt_.drop_rate;
        fc.tx_duplicate = opt_.dup_rate;
        fc.tx_reorder = opt_.reorder_rate;
        fc.tx_corrupt = opt_.corrupt_rate;
        fc.corrupt_min_size = opt_.corrupt_min_size;
        filter_ = std::make_unique<mdp::loss_filter>(fc);
        cfg_.filter = filter_->hook();
    }
}

void runner::setup()
{
    log_ = std::make_shared<spdlog::logger>("mdp_peer", std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
    log_->set_level(spdlog::level::info);
    if (!opt_.log_level.empty()) {
        log_->set_level(mdp::parse_log_level(opt_.log_level));
    }

    const bool bulk = opt_.profile == "bulk";
    const char* default_size = bulk ? "1MiB" : "64";
    sizes_ = size_spec::parse(opt_.size_text.empty() ? default_size : opt_.size_text);
    if (sizes_.min() < payload::header_size) {
        throw std::invalid_argument("--size: a message carries a " + std::to_string(payload::header_size) +
                                    "-byte test header, so the smallest size is " + std::to_string(payload::header_size));
    }
    verify_ = opt_.verify;
    const int64_t default_interval_ns = bulk ? bulk_stats_interval_ns : iops_stats_interval_ns;
    stats_interval_ns_ = (opt_.stats_interval_ns != 0) ? opt_.stats_interval_ns : default_interval_ns;

    if (opt_.pat == pattern::bi && opt_.dests.empty()) {
        throw std::invalid_argument("--pattern bi needs --dest (both peers send)");
    }
    const bool sender = !opt_.dests.empty();
    have_count_ = opt_.count.has_value();
    count_ = opt_.count.value_or(0);
    have_duration_ = opt_.duration_ns.has_value();
    duration_ns_ = opt_.duration_ns.value_or(0);
    if (sender && !have_count_ && !have_duration_) {
        have_duration_ = true;
        duration_ns_ = default_duration_ns;
    }
    warmup_ns_ = opt_.warmup_ns;
    if (warmup_ns_ > 0 && (!have_duration_ || warmup_ns_ >= duration_ns_) && sender) {
        log_->warn("--warmup {}s is ignored: it needs a --duration that is longer",
                   static_cast<double>(warmup_ns_) / ns_per_s_d);
        warmup_ns_ = 0;
    }

    derive_pace(bulk);
    configure_library(sender);
    derive_answer_sizes();
    install_faults();
    cfg_.on_error = [this](const mdp::error& e) { fail("library stopped: " + e.message); };
    cfg_.on_peer_restarted = [this](mdp::peer_id peer, const mdp::endpoint&) { verifier_.forget_peer(peer); };
}

snap runner::take_snapshot()
{
    snap s;
    s.taken = true;
    s.t = now_ns();
    s.tx_msgs = tx_msgs_;
    s.tx_bytes = tx_bytes_;
    s.resp_msgs = responses_sent_;
    s.resp_bytes = response_bytes_;
    s.tx_conf = tx_conf_;
    s.tx_conf_bytes = tx_conf_bytes_;
    s.rx_ok = rx_ok_;
    s.rx_bytes = rx_bytes_;
    const auto st = ctx_->stats_snapshot();
    s.lib_tx_packets = st.counters.tx_packets;
    s.lib_rx_packets = st.counters.rx_packets;
    const auto c = process_cpu_now();
    s.cpu_ns = c.user_ns + c.system_ns;
    return s;
}

// The measured window starts when the warm-up is over: after `warmup` from the
// start of the generation, or from the first message received by a receiver.
void runner::maybe_begin_window(int64_t now)
{
    if (w0_taken_.load(std::memory_order_acquire)) {
        return;
    }
    int64_t at = warm_at_ns_.load();
    if (at == 0) {
        const int64_t first = first_rx_ns_.load();
        if (first == 0) {
            return;
        }
        at = first + warmup_ns_;
    }
    if (now < at) {
        return;
    }
    std::scoped_lock lock(snap_m_);
    if (!w0_taken_.load()) {
        w0_ = take_snapshot();
        w0_taken_.store(true, std::memory_order_release);
    }
}

void runner::note_size(uint64_t bytes)
{
    uint64_t prev = max_message_bytes_.load(std::memory_order_relaxed);
    while (bytes > prev && !max_message_bytes_.compare_exchange_weak(prev, bytes, std::memory_order_relaxed)) {
    }
}

// One sample of the series the memory and clock verdicts are judged on: every 1024 messages of progress, or every
// 50 ms. Called from every thread that makes progress; a thread that finds the recorder busy does not wait.
void runner::sample_series(bool force)
{
    const uint64_t progress = tx_msgs_.load(std::memory_order_relaxed) + rx_ok_.load(std::memory_order_relaxed);
    if (!force && progress < series_next_progress_.load(std::memory_order_relaxed) &&
        now_ns() < series_next_ns_.load(std::memory_order_relaxed)) {
        return;
    }
    std::unique_lock<std::mutex> lock(series_m_, std::defer_lock);
    if (force) {
        lock.lock();
    } else if (!lock.try_lock()) {
        return;
    }
    series_.take(progress, ctx_->stats_snapshot());
    series_next_progress_ = progress + series_.stride();
    series_next_ns_ = now_ns() + series_.interval_ns();
}

void runner::tick(int64_t now, bool force)
{
    maybe_begin_window(now);
    sample_series(force);
    if (now >= next_sample_ns_ || force) {
        next_sample_ns_ = now + gauge_sample_ns;
        const auto st = ctx_->stats_snapshot();
        uint64_t peak = reassembly_peak_.load();
        while (st.gauges.reassembly_bytes > peak && !reassembly_peak_.compare_exchange_weak(peak, st.gauges.reassembly_bytes)) {
        }
    }
    if (now >= next_tick_ns_ || force) {
        next_tick_ns_ = now + stats_interval_ns_;
        if (csv_writer_) {
            csv_writer_->write(ctx_->stats_snapshot());
        }
    }
    if ((now >= next_print_ns_ || force) && !opt_.quiet) {
        next_print_ns_ = now + ns_per_s;
        printer_.print(ctx_->stats_snapshot());
        (void)std::fflush(stdout); // a failed write is let go, see say.h
    }
}

size_t runner::pending() const
{
    std::scoped_lock lock(tm_);
    return pending_count_ + req_open_.size();
}

void runner::complete_one()
{
    inflight_--;
    inflight_cv_.notify_one();
}

// A message reached its final outcome at the library (confirmed or given up).
void runner::handle_terminal(mdp::peer_id peer, const record& r, mdp::event_type type)
{
    const bool load = r.k == payload::kind::data || r.k == payload::kind::request;
    if (type == mdp::event_type::received_by_peer) {
        app_confirmed_++;
        if (load) {
            tx_conf_++;
            tx_conf_bytes_ += r.size;
            const int64_t now = now_ns();
            last_tx_conf_ns_ = now;
            confirm_hist_.record(static_cast<uint64_t>(std::max<int64_t>(0, now - r.sent_ns)));
            if (r.intended_ns != 0) {
                confirm_intended_hist_.record(static_cast<uint64_t>(std::max<int64_t>(0, now - r.intended_ns)));
            }
        }
        if (r.k == payload::kind::data) {
            complete_one();
        }
        return;
    }
    // refused by a closing peer: known not delivered; timeout, a restart of the peer, or a path that cannot carry a datagram
    // (counted with the timeouts): the outcome is unknown
    if (type == mdp::event_type::refused_by_peer) {
        tx_refused_++;
    } else if (type == mdp::event_type::peer_restarted) {
        tx_peer_restarted_++;
    } else {
        tx_timed_out_++;
    }
    if (r.k == payload::kind::data) {
        complete_one();
    } else if (r.k == payload::kind::request) {
        requests_timed_out_++;
        if (req_open_.erase({ peer, r.seq }) != 0) {
            complete_one();
        }
    }
}

void runner::track(mdp::peer_id peer, mdp::msg_id id, const record& r)
{
    std::scoped_lock lock(tm_);
    const auto early = early_.find(peer);
    if (early != early_.end()) {
        const auto e = early->second.find(id);
        if (e != early->second.end()) {
            const mdp::event_type type = e->second;
            early->second.erase(e);
            handle_terminal(peer, r, type);
            return;
        }
    }
    pending_[peer].emplace(id, r);
    pending_count_++;
}

void runner::on_event(const mdp::event& e)
{
    switch (e.type) {
        case mdp::event_type::delivered_by_peer:
            tx_delivered_++;
            return;
        case mdp::event_type::delivery_timeout:
            tx_delivery_timed_out_++;
            return;
        default:
            break;
    }
    std::scoped_lock lock(tm_);
    auto& map = pending_[e.peer];
    const auto it = map.find(e.id);
    if (it == map.end()) {
        early_[e.peer].emplace(e.id, e.type); // the event came before send() returned to the sender
        return;
    }
    const record r = it->second;
    map.erase(it);
    pending_count_--;
    handle_terminal(e.peer, r, e.type);
}

void runner::event_loop()
{
    name_this_thread("peer-evt");
    std::vector<mdp::event> ev;
    for (;;) {
        ev.clear();
        ctx_->poll_events(ev, events_per_poll, idle_wait);
        for (const auto& e : ev) {
            on_event(e);
        }
        if (ev.empty() && stop_evt_) {
            return;
        }
    }
}

// Builds and sends one message, waiting while the library queue is full.
bool runner::send_one(mdp::peer_id peer,
                      payload::header h,
                      size_t size,
                      mdp::buffer& scratch,
                      bool is_load,
                      int64_t intended_ns)
{
    h.src = id_;
    h.send_ts = static_cast<uint64_t>(now_ns());
    const auto span = scratch.span().first(size);
    payload::build(span, h, verify_);
    record r;
    r.sent_ns = static_cast<int64_t>(h.send_ts);
    r.intended_ns = intended_ns;
    r.k = h.k;
    r.seq = h.seq;
    r.size = size;
    for (;;) {
        const mdp::sent_message sm = ctx_->send(peer, scratch.cspan().first(size));
        if (sm.status == mdp::send_status::ok) {
            app_sent_++;
            note_size(size);
            track(peer, sm.id, r);
            return true;
        }
        if (sm.status != mdp::send_status::queue_full) {
            fail(std::string("send failed: ") + mdp::to_string(sm.status));
            return false;
        }
        if (is_load) {
            queue_full_retries_++;
        }
        if ((is_load && stop_gen_) || failed_ || ctx_->failed()) {
            return false;
        }
        std::this_thread::yield();
    }
}

// When message number `n` of the load is due (0 in a closed loop), after the wait for it in an open loop; nothing when
// the generation has run its time.
std::optional<int64_t> runner::await_due(int64_t t0, int64_t now, int64_t n, double interval_ns) const
{
    if (rate_msgs_ > 0) {
        const int64_t intended = t0 + static_cast<int64_t>(static_cast<double>(n) * interval_ns);
        if (have_duration_ && intended - t0 >= duration_ns_) {
            return std::nullopt;
        }
        // Wait for the deadline of this message: a sleep until the deadline, never one per message.
        while ((now = now_ns()) < intended && !stop_gen_ && !failed_) {
            const int64_t gap = intended - now;
            if (gap > shortest_sleep_ns) {
                std::this_thread::sleep_for(std::chrono::nanoseconds(gap - sleep_margin_ns));
            } else {
                std::this_thread::yield();
            }
        }
        return intended;
    }
    if (have_duration_ && now - t0 >= duration_ns_) {
        return std::nullopt;
    }
    return 0;
}

// Under a bound on what is in flight, waits for room; false when there is none yet.
bool runner::await_room(int64_t t0)
{
    if (outstanding_ <= 0 || inflight_ < outstanding_) {
        return true;
    }
    std::unique_lock<std::mutex> lock(inflight_m_);
    while (inflight_ >= outstanding_ && !stop_gen_ && !failed_) {
        inflight_cv_.wait_for(lock, std::chrono::milliseconds(1));
        if (have_duration_ && now_ns() - t0 >= duration_ns_ && rate_msgs_ <= 0) {
            break;
        }
    }
    return inflight_ < outstanding_;
}

// The destination of the next message: smooth weighted round robin, deterministic.
destination_state& runner::next_destination(double total_weight)
{
    size_t pick = 0;
    for (size_t i = 0; i < dests_.size(); i++) {
        dests_[i].credit += dests_[i].weight;
        if (dests_[i].credit > dests_[pick].credit) {
            pick = i;
        }
    }
    dests_[pick].credit -= total_weight;
    return dests_[pick];
}

// One message of the load, due at `intended` (0 in a closed loop), to `d`; false when it was not sent.
bool runner::send_load(destination_state& d, size_t size, int64_t intended, mdp::buffer& scratch)
{
    const bool open = rate_msgs_ > 0;
    const bool request = opt_.pat == pattern::reqresp;
    payload::header h;
    h.k = request ? payload::kind::request : payload::kind::data;
    h.seq = d.seq + 1;
    inflight_++;
    if (request) {
        std::scoped_lock lock(tm_);
        req_open_.emplace(std::make_pair(d.peer, h.seq), intended);
    }
    if (open) {
        const int64_t lag = now_ns() - intended;
        if (lag > late_send_ns) {
            late_sends_++;
        }
        uint64_t prev = lag_max_ns_.load();
        while (std::cmp_greater(lag, prev) && !lag_max_ns_.compare_exchange_weak(prev, static_cast<uint64_t>(lag))) {
        }
    }
    if (!send_one(d.peer, h, size, scratch, true, intended)) {
        inflight_--;
        if (request) {
            std::scoped_lock lock(tm_);
            req_open_.erase({ d.peer, h.seq });
        }
        return false;
    }
    d.seq++;
    tx_msgs_++;
    tx_bytes_ += size;
    if (request) {
        requests_sent_++;
    }
    return true;
}

// Tells every destination where the stream ended.
void runner::announce_end(mdp::buffer& scratch)
{
    for (const auto& d : dests_) {
        if (failed_) {
            break;
        }
        payload::header h;
        h.k = payload::kind::eos;
        h.ref_seq = d.seq;
        if (send_one(d.peer, h, payload::header_size, scratch, false)) {
            eos_sent_++;
        }
    }
}

void runner::generate()
{
    name_this_thread("peer-gen");
    std::mt19937_64 rng(opt_.seed);
    mdp::buffer scratch(sizes_.max());
    const double total_weight =
        std::ranges::fold_left(dests_, 0.0, [](double sum, const destination_state& d) { return sum + d.weight; });
    const double interval_ns = rate_msgs_ > 0 ? ns_per_s_d / rate_msgs_ : 0;

    const int64_t t0 = now_ns();
    gen_start_ns_ = t0;
    warm_at_ns_ = t0 + warmup_ns_;
    start_snap_ = take_snapshot();
    maybe_begin_window(t0);

    int64_t n = 0;
    while (!stop_gen_ && !failed_) {
        const int64_t now = now_ns();
        maybe_begin_window(now);
        if (have_count_ && n >= count_) {
            break;
        }
        const std::optional<int64_t> intended = await_due(t0, now, n, interval_ns);
        if (!intended) {
            break;
        }
        if (!await_room(t0)) {
            continue;
        }
        if (stop_gen_ || failed_) {
            break;
        }
        destination_state& d = next_destination(total_weight);
        const auto size = static_cast<size_t>(sizes_.sample(rng));
        if (!send_load(d, size, *intended, scratch)) {
            break;
        }
        n++;
        sample_series(false);
    }
    gen_end_ns_ = now_ns();
    if (n > 0 && have_duration_ && (!have_count_ || n < count_)) {
        w1_ = take_snapshot(); // the window ends with the generation
    }
    announce_end(scratch);
    gen_done_ = true;
}

void runner::flush_jobs()
{
    for (;;) {
        response_job job;
        {
            std::scoped_lock lock(jobs_m_);
            if (jobs_.empty()) {
                return;
            }
            job = jobs_.front();
        }
        if (answer_scratch_.size() < job.size) {
            answer_scratch_ = mdp::buffer(job.size);
        }
        payload::header h;
        h.k = payload::kind::response;
        h.src = id_;
        h.seq = resp_seq_[job.peer] + 1;
        h.ref_seq = job.ref_seq;
        h.ref_ts = job.ref_ts;
        h.send_ts = static_cast<uint64_t>(now_ns());
        payload::build(answer_scratch_.span().first(job.size), h, verify_);
        const mdp::sent_message sm = ctx_->send(job.peer, answer_scratch_.cspan().first(job.size));
        if (sm.status == mdp::send_status::queue_full) {
            return; // tried again at the next round
        }
        if (sm.status != mdp::send_status::ok) {
            fail(std::string("response failed: ") + mdp::to_string(sm.status));
            return;
        }
        resp_seq_[job.peer]++;
        app_sent_++;
        note_size(job.size);
        record r;
        r.sent_ns = static_cast<int64_t>(h.send_ts);
        r.k = payload::kind::response;
        r.seq = h.seq;
        r.size = job.size;
        track(job.peer, sm.id, r);
        responses_sent_++;
        response_bytes_ += job.size;
        std::scoped_lock lock(jobs_m_);
        jobs_.pop_front();
    }
}

void runner::on_message(const mdp::received_message& m)
{
    const int64_t now = now_ns();
    rx_messages_++;
    note_size(m.payload.size());
    sample_series(false);
    payload::header h;
    const verdict v = verifier_.check(m.peer, m.payload.cspan(), h);
    if (v == verdict::mismatch) {
        if (mismatch_logged_++ < mismatches_logged) {
            log_->warn("verification failed: message {} from peer {} ({} bytes)", m.id, m.peer, m.payload.size());
        }
        return;
    }
    if (v != verdict::ok) {
        return;
    }
    int64_t expected = 0;
    first_rx_ns_.compare_exchange_strong(expected, now);
    last_rx_ns_ = now;
    maybe_begin_window(now);
    rx_ok_++;
    rx_bytes_ += m.payload.size();
    if (h.k == payload::kind::response) {
        responses_received_++;
        rtt_hist_.record(static_cast<uint64_t>(std::max<int64_t>(0, now - static_cast<int64_t>(h.ref_ts))));
        if (now - static_cast<int64_t>(h.ref_ts) >=
            std::chrono::duration_cast<std::chrono::nanoseconds>(cfg_.packet_retransmission_timeout).count()) {
            // a request cannot take a retransmission timeout without a datagram of it, or of its response, having been resent
            int64_t latest = slow_completion_ns_.load();
            while (now > latest && !slow_completion_ns_.compare_exchange_weak(latest, now)) {
            }
        }
        std::scoped_lock lock(tm_);
        const auto open_request = req_open_.find({ m.peer, h.ref_seq });
        if (open_request != req_open_.end()) {
            if (open_request->second != 0) {
                rtt_intended_hist_.record(static_cast<uint64_t>(std::max<int64_t>(0, now - open_request->second)));
            }
            req_open_.erase(open_request);
            complete_one();
        } else {
            late_responses_++;
        }
        return;
    }
    oneway_hist_.record(static_cast<uint64_t>(std::max<int64_t>(0, now - static_cast<int64_t>(h.send_ts))));
    if (h.k == payload::kind::request) {
        std::scoped_lock lock(jobs_m_);
        const size_t answer = answer_sizes_ ? static_cast<size_t>(answer_sizes_->sample(answer_rng_)) : m.payload.size();
        jobs_.push_back({ .peer = m.peer, .ref_seq = h.seq, .ref_ts = h.send_ts, .size = answer });
    }
}

void runner::receive_loop()
{
    name_this_thread("peer-rx");
    std::vector<mdp::received_message> batch;
    for (;;) {
        bool idle = false;
        {
            std::scoped_lock lock(jobs_m_);
            idle = jobs_.empty();
        }
        batch.clear();
        ctx_->receive(batch, messages_per_receive, idle ? idle_wait : std::chrono::milliseconds(0));
        for (const auto& m : batch) {
            on_message(m);
        }
        flush_jobs();
        if (batch.empty() && stop_rx_) {
            return;
        }
    }
}

void runner::start_threads()
{
    evt_thread_ = std::thread([this] { event_loop(); });
    rx_thread_ = std::thread([this] { receive_loop(); });
    if (!dests_.empty()) {
        gen_thread_ = std::thread([this] { generate(); });
    } else {
        gen_done_ = true;
        run_start_ns_ = now_ns();
    }
}

// The sources the verifier saw, one row each into `rows`.
stream_counts runner::describe_streams(const verifier_totals& vt, std::vector<source_row>& rows) const
{
    const auto streams = verifier_.streams();
    stream_counts n;
    std::set<uint32_t> sources;
    for (const auto& [k, ss] : streams) {
        n.missing += ss.missing();
        n.ended += (ss.eos && k.cls == 0) ? 1 : 0;
        sources.insert(k.src);
        source_row r;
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
    if (!verify_) {
        n.ended = vt.eos_sources;
    }
    n.sources = sources.size();
    return n;
}

// What the run was asked to do, and how long its parts took.
void runner::describe_run(summary& s) const
{
    s.schema = MDP_PEER_SUMMARY_SCHEMA_VERSION;
    s.tool = "mdp_peer";
    s.profile = opt_.profile;
    s.pattern = pattern_name(opt_.pat);
    const char* sending_role = opt_.pat == pattern::uni ? "sender" : "both";
    s.role = dests_.empty() ? "receiver" : sending_role;
    s.source_id = id_;
    s.listen = mdp::to_string(ctx_->local_endpoint());
    for (const auto& d : opt_.dests) {
        s.destinations += (s.destinations.empty() ? "" : ",") + d.host + ":" + d.port + "@" + std::format("{:g}", d.weight);
    }
    s.size_spec = sizes_.text();
    s.rate_spec = opt_.rate_text.empty() ? "max" : opt_.rate_text;
    const char* sending_mode = rate_msgs_ > 0 ? "open_loop" : "closed_loop";
    s.mode = dests_.empty() ? "receive_only" : sending_mode;
    s.outstanding = static_cast<uint64_t>(std::max<int64_t>(0, outstanding_));
    s.verify = verify_;
    s.seed = opt_.seed;
    s.checksum = cfg_.checksum == mdp::checksum_mode::crc32c ? "crc32c" : "off";
    {
        std::string c = cfg_.to_string();
        std::ranges::replace(c, '\n', ';');
        if (!c.empty() && c.back() == ';') {
            c.pop_back();
        }
        s.library_config = c;
    }
    s.requested_duration_s = have_duration_ ? static_cast<double>(duration_ns_) / ns_per_s_d : 0;
    s.requested_count = static_cast<uint64_t>(count_);
    s.warmup_s = w0_taken_ && w0_.t > start_snap_.t ? static_cast<double>(w0_.t - start_snap_.t) / ns_per_s_d : 0;
    const double t_run = static_cast<double>(drain_end_ns_ - run_start_ns_) / ns_per_s_d;
    s.run_s = t_run;
    s.generation_s = gen_end_ns_ > 0 ? static_cast<double>(gen_end_ns_ - gen_start_ns_) / ns_per_s_d : t_run;
    s.drain_s = gen_end_ns_ > 0 ? static_cast<double>(drain_end_ns_ - gen_end_ns_) / ns_per_s_d : 0;
}

void runner::count_messages(summary& s, const verifier_totals& vt, const stream_counts& n) const
{
    s.tx_messages = tx_msgs_;
    s.tx_payload_bytes = tx_bytes_;
    s.tx_confirmed = tx_conf_;
    s.tx_delivered_confirmed = tx_delivered_;
    s.tx_timed_out = tx_timed_out_;
    s.tx_delivery_timed_out = tx_delivery_timed_out_;
    s.tx_peer_restarted = tx_peer_restarted_;
    s.tx_refused = tx_refused_;
    s.send_queue_full_retries = queue_full_retries_;
    s.late_sends = late_sends_;
    s.schedule_lag_max_us = static_cast<double>(lag_max_ns_) / ns_per_us_d;
    s.requests_sent = requests_sent_;
    s.responses_received = responses_received_;
    s.requests_timed_out = requests_timed_out_;
    s.late_responses = late_responses_;
    s.responses_sent = responses_sent_;
    s.eos_sent = eos_sent_;
    s.rx_messages = rx_messages_;
    s.rx_verified = vt.ok;
    s.rx_verified_bytes = vt.ok_bytes;
    s.rx_mismatches = vt.mismatches;
    s.rx_mismatch_checksum = vt.mismatch_crc;
    s.rx_mismatch_other = vt.mismatch_other;
    s.rx_duplicates = vt.duplicates;
    s.rx_missing = n.missing;
    s.rx_sources = n.sources;
    s.rx_sources_ended = n.ended;
    s.delivered_digest = hex64(vt.digest);
}

// The window of the rates and what was moved in it; true when the rates are counted from what was received.
bool runner::measure_rates(summary& s)
{
    // The window of the rates.
    snap a = w0_taken_ ? w0_ : start_snap_;
    snap b = w1_;
    if (!b.taken) {
        b = take_snapshot();
        const int64_t last = std::max(last_rx_ns_.load(), last_tx_conf_ns_.load());
        if (last > a.t) {
            b.t = last;
        }
        s.window_basis = dests_.empty() ? "receive" : "count";
    } else {
        s.window_basis = "duration";
    }
    if (!a.taken) { // a receiver that never saw a message
        a = b;
    }
    const double win = static_cast<double>(b.t - a.t) / ns_per_s_d;
    s.window_s = win > 0 ? win : 0;
    const uint64_t d_rx = b.rx_ok - a.rx_ok;
    const uint64_t d_rx_bytes = b.rx_bytes - a.rx_bytes;
    const uint64_t d_tx = b.tx_conf - a.tx_conf;
    const uint64_t d_tx_bytes = b.tx_conf_bytes - a.tx_conf_bytes;
    const bool from_rx = d_rx > 0 || (d_tx == 0);
    const uint64_t msgs = from_rx ? d_rx : d_tx;
    const uint64_t bytes = from_rx ? d_rx_bytes : d_tx_bytes;
    s.rate_source = from_rx ? "rx_verified" : "tx_confirmed";
    if (win > 0) {
        s.msgs_per_s = static_cast<double>(msgs) / win;
        s.payload_gbytes_per_s = static_cast<double>(bytes) / win / bytes_per_gb;
        s.payload_gbit_per_s = s.payload_gbytes_per_s * bits_per_byte_d;
        s.tx_packets_per_s = static_cast<double>(b.lib_tx_packets - a.lib_tx_packets) / win;
        s.rx_packets_per_s = static_cast<double>(b.lib_rx_packets - a.lib_rx_packets) / win;
        // A message is one send() or one receive() of the application: the load sent, the responses sent, the
        // messages received.
        const uint64_t handled = (b.tx_msgs - a.tx_msgs) + (b.resp_msgs - a.resp_msgs) + d_rx;
        const uint64_t handled_bytes = (b.tx_bytes - a.tx_bytes) + (b.resp_bytes - a.resp_bytes) + d_rx_bytes;
        if (handled > 0) {
            s.cpu_ns_per_msg = static_cast<double>(b.cpu_ns - a.cpu_ns) / static_cast<double>(handled);
        }
        if (handled_bytes > 0) {
            s.cpu_ns_per_byte = static_cast<double>(b.cpu_ns - a.cpu_ns) / static_cast<double>(handled_bytes);
        }
    }

    const bool bulk = opt_.profile == "bulk";
    s.primary_metric = bulk ? "payload_gbytes_per_s" : "messages_per_s";
    s.primary_value = bulk ? s.payload_gbytes_per_s : s.msgs_per_s;
    s.primary_unit = bulk ? "GB/s" : "msg/s";
    return from_rx;
}

// CPU time of the process and its threads, and the application's latencies.
void runner::measure_costs(summary& s) const
{
    const auto cpu = process_cpu_now();
    s.cpu_user_s = static_cast<double>(cpu.user_ns) / ns_per_s_d;
    s.cpu_system_s = static_cast<double>(cpu.system_ns) / ns_per_s_d;
    s.cpu_threads_known = threads_at_end_.known;
    s.cpu_recv_thread_s = threads_at_end_.recv_s;
    s.cpu_send_thread_s = threads_at_end_.send_s;
    s.cpu_app_threads_s = threads_at_end_.app_s;

    // The histogram of one summary kind: samples, mean and percentiles in microseconds.
    const auto fill = [](const mdp::histogram& h,
                         auto& count,
                         auto& mean,
                         auto& p50,
                         auto& p90,
                         auto& p95,
                         auto& p99,
                         auto& p999,
                         auto& max) {
        count = h.count();
        mean = h.mean() / ns_per_us_d;
        p50 = static_cast<double>(h.quantile(p50_rank)) / ns_per_us_d;
        p90 = static_cast<double>(h.quantile(p90_rank)) / ns_per_us_d;
        p95 = static_cast<double>(h.quantile(p95_rank)) / ns_per_us_d;
        p99 = static_cast<double>(h.quantile(p99_rank)) / ns_per_us_d;
        p999 = static_cast<double>(h.quantile(p999_rank)) / ns_per_us_d;
        max = static_cast<double>(h.max()) / ns_per_us_d;
    };
#define FILL(hist, p)                                                                                                          \
    fill(hist, s.p##_count, s.p##_us_mean, s.p##_us_p50, s.p##_us_p90, s.p##_us_p95, s.p##_us_p99, s.p##_us_p999, s.p##_us_max)
    FILL(confirm_hist_, confirm);
    FILL(confirm_intended_hist_, confirm_intended);
    FILL(oneway_hist_, oneway);
    FILL(rtt_hist_, rtt);
    FILL(rtt_intended_hist_, rtt_intended);
#undef FILL
}

// What recovering from loss cost, and how the drain ended.
void runner::measure_recovery(summary& s, const mdp::stats& st) const
{
    // The library's own counters, taken where it decides to send, before this peer's fault filter.
    if (st.counters.tx_decided_bytes > 0) {
        s.retransmitted_bytes_share = static_cast<double>(st.counters.tx_decided_retransmission_bytes) /
                                      static_cast<double>(st.counters.tx_decided_bytes);
    }
    // The recovery of a request after a scripted burst or outage: the filter's last drop to the completion of the
    // latest request that took a retransmission timeout or more. Known only with a script or an outage.
    if (filter_ && (!opt_.script.empty() || opt_.outage_ns > 0)) {
        const int64_t last_drop = filter_->tx_counts().last_drop_ns;
        const int64_t slow = slow_completion_ns_;
        if (last_drop > 0 && slow > 0) {
            s.request_recovery_known = true;
            s.request_recovery_ms = static_cast<double>(slow - last_drop) / ns_per_ms_d;
        }
    }
    s.reassembly_bytes_peak = reassembly_peak_;

    s.drain_completed = drain_completed_ && library_quiet_;
}

// What the verdicts are a function of.
run_evidence runner::gather_evidence(const summary& s,
                                     const mdp::stats& st,
                                     const verifier_totals& vt,
                                     uint64_t missing_messages)
{
    run_evidence ev;
    ev.role = s.role;
    ev.verify = verify_;
    ev.receives_load = s.role != "sender";
    ev.completion_defined = !dests_.empty() || opt_.expect_sources > 0;
    ev.expect_sources = static_cast<uint64_t>(std::max(0, opt_.expect_sources));
    ev.expected_sources_met = opt_.expect_sources == 0 || verifier_.complete(static_cast<uint64_t>(opt_.expect_sources));
    ev.rx_messages = rx_messages_;
    ev.rx_verified = vt.ok;
    ev.rx_mismatches = vt.mismatches;
    ev.rx_duplicates = vt.duplicates;
    ev.rx_control = vt.eos_sources;
    ev.rx_missing = missing_messages;
    ev.app_sent = app_sent_;
    ev.app_confirmed = app_confirmed_;
    ev.app_timed_out = tx_timed_out_;
    ev.app_restarted = tx_peer_restarted_;
    ev.app_refused = tx_refused_;
    {
        std::scoped_lock lock(tm_);
        ev.outstanding_at_stop = pending_count_;
    }
    ev.requests_sent = requests_sent_;
    ev.responses_received = responses_received_;
    ev.lib_messages_delivered = st.counters.messages_delivered;
    ev.lib_confirmed_received = st.counters.messages_confirmed_received;
    ev.lib_timed_out = st.counters.messages_timed_out + st.counters.messages_datagram_exceeds_mtu;
    ev.lib_peer_restarted = st.counters.messages_peer_restarted;
    ev.lib_refused = st.counters.messages_refused_by_peer;
    ev.lib_window_anomalies = st.counters.window_anomalies;
    ev.drain_completed = drain_completed_;
    ev.library_quiet = library_quiet_;
    ev.drain_pending_transmissions = drain_stats_.gauges.pending_transmissions;
    ev.drain_incomplete_messages = drain_stats_.gauges.incomplete_messages;
    ev.drain_reassembly_bytes = drain_stats_.gauges.reassembly_bytes;
    ev.drain_delivery_queue_length = drain_stats_.gauges.delivery_queue_length;
    ev.library_failed = ctx_->failed();
    {
        std::scoped_lock lock(fail_m_);
        std::set<std::string> seen;
        for (const auto& f : failures_) {
            if (seen.insert(f).second) {
                ev.library_errors += (ev.library_errors.empty() ? "" : "; ") + f;
            }
        }
    }
    ev.limit_rx_queue = cfg_.max_rx_queue;
    ev.limit_reassembly_bytes = cfg_.reassembly_limit();
    ev.limit_incomplete_messages = cfg_.max_incomplete_messages;
    ev.limit_enqueued_messages = cfg_.max_enqueued_messages;
    ev.message_bytes_max = max_message_bytes_;
    ev.rss_slack_bytes = opt_.rss_slack.value_or(rss_slack_base + (4 * ev.message_bytes_max));
    ev.rss_limit_bytes = opt_.rss_limit;
    const uint64_t load_messages = tx_msgs_ + vt.ok;
    ev.message_bytes_mean = (load_messages != 0U) ? (tx_bytes_ + vt.ok_bytes) / load_messages : 0;
    ev.clock_step_limit_ns = static_cast<uint64_t>(opt_.clock_step_limit_ns);
    {
        std::scoped_lock lock(series_m_);
        ev.rss_available = series_.rss_available();
        ev.series = series_.samples();
    }
    return ev;
}

summary runner::build_summary(const mdp::stats& st, std::vector<source_row>& rows, verdict_document& verdicts)
{
    summary s;
    const auto vt = verifier_.totals();
    const stream_counts n = describe_streams(vt, rows);
    describe_run(s);
    count_messages(s, vt, n);
    const bool from_rx = measure_rates(s);
    measure_costs(s);
    measure_recovery(s, st);

    // The verdicts: the exit status, the failure text and the label of the rates are all derived from them.
    verdicts = evaluate(gather_evidence(s, st, vt, n.missing));
    s.failure = failure_text(verdicts);
    s.exit_status = static_cast<uint64_t>(exit_status_of(verdicts));
    s.verification_clean = verify_ && verdicts.verdicts.integrity.status != "fail" &&
                           verdicts.verdicts.unique_delivery.status != "fail" &&
                           verdicts.verdicts.loss_accounting.status != "fail";

    // Goodput only for verified, drained, clean messages counted at the receiver (unverified numbers are wire rates).
    const bool good =
        from_rx && verify_ && s.verification_clean && s.drain_completed && s.exit_status == 0 && verdicts.eligible;
    s.primary_label = good ? "goodput" : "wire rate";
    return s;
}

void runner::finish()
{
    // Everything pending resolved or the drain timed out; keep answering a little.
    const auto linger_end = now_ns() + opt_.linger_ns;
    while (now_ns() < linger_end && !failed_) {
        tick(now_ns(), false);
        std::this_thread::sleep_for(linger_step);
    }
}

// Binds the context: the given port, or the first free one from port_base.
void runner::bind_context()
{
    if (opt_.listen_port) {
        cfg_.listen = mdp::resolve(opt_.listen_host, std::to_string(*opt_.listen_port));
        ctx_ = std::make_unique<mdp::context>(cfg_);
        return;
    }
    const int first = opt_.port_base;
    const int last = std::min(65535, first + opt_.port_tries - 1);
    for (int port = first; port <= last; port++) {
        cfg_.listen = mdp::resolve(opt_.listen_host, std::to_string(port));
        try {
            ctx_ = std::make_unique<mdp::context>(cfg_);
            return;
        } catch (const std::system_error& e) {
            if (e.code() != std::errc::address_in_use) {
                throw;
            }
        }
    }
    throw std::runtime_error("no free UDP port on " + opt_.listen_host + " from " + std::to_string(first) + " to " +
                             std::to_string(last) + " (see --port-base, --port-tries or give --listen a port)");
}

void runner::connect_destinations()
{
    for (const auto& d : opt_.dests) {
        destination_state ds;
        ds.name = d.host + ":" + d.port;
        ds.peer = ctx_->connect(mdp::resolve(d.host, d.port));
        ds.weight = d.weight;
        dests_.push_back(ds);
    }
}

// Throws when the time series cannot be written.
void runner::open_series()
{
    if (!opt_.csv_path.empty()) {
        csv_.open(opt_.csv_path);
        if (!csv_) {
            throw std::runtime_error("cannot write " + opt_.csv_path);
        }
        csv_writer_ = std::make_unique<mdp::stats_csv_writer>(csv_);
    }
}

void runner::announce_start() const
{
    if (!opt_.quiet) {
        const char* loop = rate_msgs_ > 0 ? "open loop" : "closed loop";
        say(stdout,
            "mdp_peer {} listening on {}, profile {}, {}, size {}{}\n",
            pattern_name(opt_.pat),
            mdp::to_string(ctx_->local_endpoint()),
            opt_.profile,
            dests_.empty() ? "receive only" : loop,
            sizes_.text(),
            verify_ ? "" : ", verification off");
        (void)std::fflush(stdout); // a failed write is let go, see say.h
    }
}

void runner::await_load_end()
{
    // Generation phase: until the generator ends (sender), or until the time is
    // up, the expected sources are complete or the user interrupts (receiver).
    const int64_t listen_end = have_duration_ ? run_start_ns_ + duration_ns_ : 0;
    next_tick_ns_ = next_print_ns_ = next_sample_ns_ = run_start_ns_;
    while (!failed_ && !ctx_->failed()) {
        const int64_t now = now_ns();
        tick(now, false);
        if (g_interrupted) {
            stop_gen_ = true;
        }
        if (!dests_.empty()) {
            if (gen_done_) {
                break;
            }
        } else if (g_interrupted || ((listen_end != 0) && now >= listen_end) ||
                   (opt_.expect_sources > 0 && verifier_.complete(static_cast<uint64_t>(opt_.expect_sources)))) {
            break;
        }
        std::this_thread::sleep_for(idle_wait);
    }
    if (gen_thread_.joinable()) {
        gen_thread_.join();
    }
    if (gen_end_ns_ == 0) {
        gen_end_ns_ = now_ns();
    }
}

void runner::drain()
{
    // Drain: nothing pending, every announced stream complete.
    const int64_t drain_deadline = now_ns() + opt_.drain_timeout_ns;
    drain_completed_ = false;
    while (!failed_ && !ctx_->failed()) {
        const int64_t now = now_ns();
        tick(now, false);
        bool jobs_empty = false;
        {
            std::scoped_lock lock(jobs_m_);
            jobs_empty = jobs_.empty();
        }
        const bool streams_done = opt_.expect_sources == 0 || verifier_.complete(static_cast<uint64_t>(opt_.expect_sources));
        if (pending() == 0 && jobs_empty && streams_done) {
            drain_completed_ = true;
            break;
        }
        if (now >= drain_deadline || (g_interrupted && now >= drain_deadline - opt_.drain_timeout_ns + interrupted_drain_ns)) {
            break;
        }
        std::this_thread::sleep_for(idle_wait);
    }
    if (const auto e = ctx_->last_error()) {
        fail("library stopped: " + e->message);
    }
}

void runner::stop_library_and_threads()
{
    // Stop the library with its sequence while the application threads still take what it holds: what the library
    // confirmed reaches receive(), what the peers refused reaches poll_events(); then the threads end.
    library_quiet_ = ctx_->stop(stop_budget, stop_budget);
    stop_rx_ = true;
    rx_thread_.join();
    stop_evt_ = true;
    evt_thread_.join();
    if (const auto e = ctx_->last_error(); e && !failed_) {
        fail("library stopped: " + e->message);
    }
}

// Every result file the command line named; false when one of them did not get its text.
bool runner::write_documents(const summary& s,
                             const std::vector<source_row>& rows,
                             const verdict_document& verdicts,
                             const mdp::stats& st) const
{
    bool written = true;
    if (!opt_.verdicts_path.empty()) {
        written = write_results(opt_.verdicts_path, write_verdicts(verdicts) + "\n");
    }
    if (!opt_.json_path.empty()) {
        written = write_results(opt_.json_path, summary_to_json(s, rows, mdp::stats_to_json(st)) + "\n") && written;
    }
    if (!opt_.summary_csv_path.empty()) {
        written = write_results(opt_.summary_csv_path, summary_csv_header() + "\n" + summary_csv_row(s) + "\n") && written;
    }
    return written;
}

void runner::print_summary(const summary& s, const verdict_document& verdicts) const
{
    if (!opt_.quiet) {
        say(stdout,
            "\nsummary: profile {}, pattern {}, {}, drain {}\n",
            s.profile,
            s.pattern,
            s.mode,
            s.drain_completed ? "completed" : "NOT completed");
        say(stdout,
            "  primary: {} = {:.6g} {} ({}, counted from {})\n",
            s.primary_metric,
            s.primary_value,
            s.primary_unit,
            s.primary_label,
            s.rate_source);
        say(stdout,
            "  also:    {:.6g} msg/s, {:.6g} GB/s, {:.6g} Gbit/s over {:.3f} s\n",
            s.msgs_per_s,
            s.payload_gbytes_per_s,
            s.payload_gbit_per_s,
            s.window_s);
        say(stdout,
            "  sent {} (confirmed {}, timed out {})  received {} verified {}  mismatches {} duplicates {} missing {}\n",
            s.tx_messages,
            s.tx_confirmed,
            s.tx_timed_out,
            s.rx_messages,
            s.rx_verified,
            s.rx_mismatches,
            s.rx_duplicates,
            s.rx_missing);
        say(stdout, "  verdicts: {}\n", verdict_line(verdicts));
        if (!s.failure.empty()) {
            say(stdout, "  FAILED: {}\n", s.failure);
        }
        (void)std::fflush(stdout); // a failed write is let go, see say.h
    }
}

int runner::run()
{
    setup();
    (void)std::signal(SIGINT, on_signal); // fails only for a number that is no signal
    (void)std::signal(SIGTERM, on_signal);

    bind_context();
    ctx_->start();
    id_ = opt_.id ? *opt_.id : ctx_->local_endpoint().port();
    connect_destinations();
    if (!opt_.cpu_app.empty()) {
        pin_this_thread(opt_.cpu_app);
    }
    open_series();
    announce_start();

    run_start_ns_ = now_ns();
    start_threads();

    await_load_end();
    drain();
    if (drain_completed_) {
        finish();
    }
    drain_end_ns_ = now_ns();
    threads_at_end_ = thread_cpu_now();
    drain_stats_ = ctx_->stats_snapshot();
    tick(now_ns(), true);

    stop_library_and_threads();
    const mdp::stats st = ctx_->stats_snapshot();
    bool written = true; // every file of the results the command line named
    if (csv_writer_) {
        csv_writer_->write(st);
        csv_.close();
        written = report_written(csv_, opt_.csv_path);
    }

    std::vector<source_row> rows;
    verdict_document verdicts;
    summary s = build_summary(st, rows, verdicts);
    written = write_documents(s, rows, verdicts, st) && written;
    print_summary(s, verdicts);
    if (!s.failure.empty() && opt_.quiet) {
        say(stderr, "mdp_peer: {}\n", s.failure);
    }
    // Results that are lost are an error of the setup, whatever the verdicts say.
    return written ? static_cast<int>(s.exit_status) : 2;
}

// --evaluate: the verdicts of the evidence stored in a verdict document, printed as a verdict document.
int evaluate_file(const std::string& path)
{
    std::ifstream f(path);
    if (!f) {
        say(stderr, "mdp_peer: cannot read {}\n", path);
        return 2;
    }
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    run_evidence ev;
    std::string error;
    if (!read_evidence(text, ev, error)) {
        say(stderr, "mdp_peer: {}: {}\n", path, error);
        return 2;
    }
    const verdict_document d = evaluate(ev);
    say(stdout, "{}\n", write_verdicts(d));
    return exit_status_of(d) != 0 || !d.eligible ? 1 : 0;
}

} // namespace

int run(const options& opt)
{
    if (!opt.evaluate_path.empty()) {
        return evaluate_file(opt.evaluate_path);
    }
    try {
        runner r(opt);
        return r.run();
    } catch (const std::exception& e) {
        say(stderr, "mdp_peer: {}\n", e.what());
        return 2;
    }
}

} // namespace peer
