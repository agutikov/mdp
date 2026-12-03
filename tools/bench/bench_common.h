#pragma once

// What the baseline programs of tools/bench (udp_mmsg, tcp_framed) share: the flags of a run, the accounting of what was
// sent and received, the verification of the payloads of src/peer (the same header, fill, checksum and per-source sequence
// rules as mdp_peer), the window of the rates, the series of the verdicts, and the output: the summary, the statistics
// document, the CSV series and the verdicts, in the formats of mdp_peer, so that tools/run_record.py and the verdicts of
// the run treat a baseline like mdp_peer.
//
// Nothing here links the library: the only header of include/mdp used is histogram.h, a value type of the same
// percentile estimator as the summary of mdp_peer (tools/check_baselines.sh holds it).

#include "payload.h"
#include "sampler.h"
#include "summary.h"
#include "verdicts.h"
#include "verifier.h"

#include "mdp/histogram.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace payload = peer::payload;

namespace CLI {
class App;
}

namespace bench {

int64_t now_ns();

// ---- flags -----------------------------------------------------------------------------------------------------------

struct options
{
    std::string tool;
    std::string listen = "0.0.0.0:0"; // HOST:PORT
    std::vector<std::string> dest;    // HOST:PORT of the one peer this process talks to (sender, requester)
    std::string pattern = "uni";      // uni or reqresp
    std::string profile = "iops";
    uint64_t size = 0;         // 0: the profile's
    int64_t count = 0;         // 0: none
    std::string duration_text; // empty: none (a sender with neither count nor duration runs 10 s)
    std::string warmup_text;
    uint64_t outstanding = 0; // 0: the profile's (reqresp)
    double rate = 0;          // messages per second, 0: not paced
    uint32_t id = 0;          // 0: the port
    int expect_sources = 0;
    bool no_verify = false;
    bool quiet = false;
    bool hold = false; // wait for the end of the standard input before exiting
    std::string json, csv, summary_csv, verdicts;
    std::string drain_timeout_text = "30s";
    std::string linger_text = "500ms";
    std::string request_timeout_text = "1s";
    std::string stats_interval_text;
    uint64_t inject_corruption = 0; // every Nth message built has one bit flipped after its checksum (a negative test)
    // A responder of known cost (the harness's known-answer checks): each request answered first spends `work_ns` of the
    // thread's CPU time; for the first `work_initial_for` after the first request, `work_initial_ns` instead (a ramp)
    uint64_t work_ns = 0, work_initial_ns = 0;
    std::string work_initial_for_text = "0s";
    std::vector<int> cpu;

    // Derived by finalize()
    bool verify = true;
    int64_t work_initial_for_ns = 0;
    int64_t duration_ns = 0, warmup_ns = 0, drain_timeout_ns = 0, linger_ns = 0, request_timeout_ns = 0, stats_interval_ns = 0;
    bool requester() const { return !dest.empty() && pattern == "reqresp"; }
    bool responder() const { return dest.empty() && pattern == "reqresp"; }
    bool sends() const { return !dest.empty(); }
    std::string role() const { return dest.empty() ? "receiver" : (pattern == "uni" ? "sender" : "both"); }
};

// The flags every baseline has. `finalize` applies the profile's defaults and checks the values (throws std::invalid_argument).
void add_common_options(CLI::App& app, options& o);
void finalize(options& o);
int64_t parse_duration_ns(const std::string& text);
// HOST:PORT, :PORT or PORT (a bare port is this host).
void split_endpoint(const std::string& text, std::string& host, std::string& port);

// ---- payloads --------------------------------------------------------------------------------------------------------

// What a receiver tells the sender at the end of a run: how many good messages of its stream it got. The baselines have no
// confirmations; this is what turns "sent" into "confirmed or lost" so that the loss accounting of the verdicts can be judged.
struct report
{
    uint64_t good = 0;     // good load messages of the stream (distinct)
    uint64_t eos_seen = 0; // 1 when the end marker arrived
    uint64_t bytes = 0;    // their payload bytes
};
inline constexpr size_t report_body_size = 32;
inline constexpr uint64_t report_magic = 0x31504552444d5042ull; // "BPMDREP1", little endian
void put_report(std::span<std::byte> out, const report& r);
// True when `in` is a report body (the magic is checked, the size is report_body_size).
bool get_report(std::span<const std::byte> in, report& r);

// ---- the accounting of one process -----------------------------------------------------------------------------------

struct finish_info
{
    bool drain_completed = false;
    bool transport_quiet = true;      // the transport closed cleanly
    std::string errors;               // transport failures, semicolon separated
    uint64_t outstanding_at_stop = 0; // sent messages that never learned their fate (no report arrived)
    bool wire_rate_only =
        false; // the transport has no delivery guarantee: the rates are labelled wire rate whatever the verdicts say
    uint64_t incomplete_messages = 0, reassembly_bytes = 0; // gauges at the end of the drain
    uint64_t limit_incomplete_messages = 0, limit_reassembly_bytes = 0;
    std::string settings; // what the transport ran with (flags), in summary.library_config
};

class account
{
public:
    account(const options& o, std::string tool);

    // ---- identity
    void set_listen(const std::string& endpoint) { listen_ = endpoint; }
    void set_id(uint32_t id) { id_ = id; }
    void set_socket(uint64_t receive_buffer, uint64_t send_buffer, uint64_t max_datagram)
    {
        socket_receive_buffer_ = receive_buffer, socket_send_buffer_ = send_buffer, max_datagram_on_wire_ = max_datagram;
    }
    uint32_t id() const { return id_; }
    const options& opt() const { return o_; }
    // The payload size of load message number `seq` (fixed).
    uint64_t size() const { return size_; }

    // ---- sending
    // Builds the payload of a message of `size` bytes into `buf` (the checksum and fill when verifying; one bit flipped
    // afterwards when the corruption flag asks for it).
    void build(std::span<std::byte> buf, payload::kind k, uint64_t seq, uint64_t ref_seq, uint64_t ref_ts);
    void sent_load(uint64_t bytes, bool request);
    void sent_response(uint64_t bytes);
    // The configured cost of answering one request: spins until the calling thread has used that much CPU time (the
    // thread's CPU clock, so a preemption does not count and the frequency does not change the cost asked for).
    void spend_work();
    void sent_eos();
    void request_timed_out() { requests_timed_out_++; }

    // ---- receiving
    struct rx_info
    {
        peer::verdict v = peer::verdict::mismatch;
        payload::header h;
    };
    // Verifies one message of source `from` and counts it; a good response adds a round trip, a good load message a
    // one-way time.
    rx_info received(peer::source_ref from, std::span<const std::byte> msg);
    void late_response() { late_responses_++; }

    // ---- wire counters (a "packet" is a datagram for udp_mmsg and a frame for tcp_framed)
    void wire_tx_data(uint64_t bytes, uint64_t packets = 1);
    void wire_tx_report(uint64_t bytes);
    void wire_rx_data(uint64_t bytes, uint64_t packets = 1);
    void wire_rx_report(uint64_t bytes);
    void wire_rx_malformed(uint64_t bytes, bool short_header);
    void io_send(uint64_t calls, uint64_t datagrams) { sendmmsg_calls_ += calls, sendmmsg_datagrams_ += datagrams; }
    void io_recv(uint64_t calls, uint64_t datagrams) { recvmmsg_calls_ += calls, recvmmsg_datagrams_ += datagrams; }
    void reassembly_expired(uint64_t n) { reassemblies_expired_ += n; }
    void set_gauges(uint64_t incomplete, uint64_t reassembly_bytes)
    {
        gauge_incomplete_ = incomplete, gauge_reassembly_ = reassembly_bytes;
    }

    // ---- reports
    // The report of the stream of source `src` (class 0: data and requests, 1: responses) that this process received.
    report make_report(uint32_t src, int cls) const;
    // The report of peer `from` on what this process sent it: those messages are confirmed, the rest were lost.
    void apply_report(const report& r, uint64_t from);
    // The reports expected have arrived: one from the peer of a sender, one from each expected source for a responder.
    bool report_applied() const;
    uint64_t app_sent() const { return app_sent_; }
    // The end of stream announced by every expected source and everything announced arrived.
    bool sources_complete() const;
    uint64_t sources_ended() const;
    // The number of load messages sent (requests included): what the end marker announces.
    uint64_t load_sent() const { return tx_msgs_; }
    uint64_t rx_messages() const { return rx_messages_; }
    int64_t last_rx_ns() const { return last_rx_ns_; }

    // ---- time and windows
    void begin(); // the run starts now
    // Marks the generation (the load) over. Call once.
    void generation_ended();
    // Called often: starts the window after the warm-up, samples the series and the CSV when due.
    void tick(int64_t now);
    void progress_made(int64_t now) { last_progress_ns_ = now; }
    int64_t run_start_ns() const { return run_start_ns_; }

    // ---- the end
    // Writes the outputs and prints the summary; returns the exit status.
    int finish(const finish_info& f);

private:
    struct snap
    {
        bool taken = false;
        int64_t t = 0;
        uint64_t tx_msgs = 0, tx_bytes = 0, resp_msgs = 0, resp_bytes = 0, rx_ok = 0, rx_bytes = 0, tx_packets = 0,
                 rx_packets = 0;
        uint64_t cpu_ns = 0;
    };
    snap take_snapshot() const;
    std::string stats_json(const finish_info& f) const;
    std::vector<std::pair<std::string, uint64_t>> stats_values(const finish_info* f) const;
    void write_csv_row(const finish_info* f);
    void sample_series();

    options o_;
    std::string tool_, listen_;
    uint32_t id_ = 0;
    uint64_t size_ = 0;
    peer::verifier verifier_;

    // counters
    uint64_t tx_msgs_ = 0, tx_bytes_ = 0, requests_sent_ = 0, resp_msgs_ = 0, resp_bytes_ = 0, eos_sent_ = 0, app_sent_ = 0;
    uint64_t confirmed_load_ = 0, app_confirmed_ = 0, app_timed_out_ = 0, requests_timed_out_ = 0, late_responses_ = 0,
             responses_received_ = 0;
    uint64_t rx_messages_ = 0, rx_ok_ = 0, rx_bytes_ = 0;
    uint64_t built_ = 0;
    uint64_t max_message_bytes_ = 0;
    // wire
    uint64_t tx_data_packets_ = 0, tx_data_bytes_ = 0, tx_report_packets_ = 0, tx_report_bytes_ = 0;
    uint64_t rx_data_packets_ = 0, rx_data_bytes_ = 0, rx_report_packets_ = 0, rx_report_bytes_ = 0, rx_malformed_packets_ = 0,
             rx_malformed_bytes_ = 0, malformed_short_ = 0;
    uint64_t sendmmsg_calls_ = 0, sendmmsg_datagrams_ = 0, recvmmsg_calls_ = 0, recvmmsg_datagrams_ = 0,
             reassemblies_expired_ = 0;
    uint64_t gauge_incomplete_ = 0, gauge_reassembly_ = 0;
    std::map<uint64_t, report> reports_; // by the peer that sent it
    uint64_t socket_receive_buffer_ = 0, socket_send_buffer_ = 0, max_datagram_on_wire_ = 0;

    mdp::histogram rtt_, oneway_;
    int64_t run_start_ns_ = 0, gen_start_ns_ = 0, gen_end_ns_ = 0, drain_end_ns_ = 0;
    int64_t first_rx_ns_ = 0, last_rx_ns_ = 0, last_progress_ns_ = 0;
    snap start_snap_, w0_, w1_;
    bool w0_taken_ = false;
    int64_t work_first_ns_ = 0;
    uint64_t work_requests_ = 0, work_spent_ns_ = 0;
    peer::sample_buffer series_;
    uint64_t next_sample_progress_ = 0;
    int64_t next_sample_ns_ = 0;
    int64_t next_csv_ns_ = 0;
    std::string csv_text_;
};

} // namespace bench
