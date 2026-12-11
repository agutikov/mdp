#include "mdp/context.h"

#include "engine.h"
#include "instance.h"
#include "mdp/batch.h"
#include "mdp/config.h"
#include "mdp/messages.h"
#include "mdp/stats.h"
#include "memory_plan.h"
#include "mtu.h"
#include "mutation.h" // NOLINT(misc-include-cleaner): used inside #ifdef MDP_MUTATIONS
#include "payload_copy.h"
#include "peer.h"
#include "receiver.h"
#include "receiver_window.h"
#include "sender.h"
#include "sender_window.h"
#include "stat_counters.h"
#include "timing.h"
#include "wake.h"

#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <linux/udp.h>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <netinet/in.h>
#include <optional>
#include <pthread.h>
#include <sched.h>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace mdp {

std::string to_string(const endpoint& ep)
{
    return ep.address().to_string() + ":" + std::to_string(ep.port());
}

endpoint resolve(const std::string& host, const std::string& service)
{
    asio::io_context io;
    asio::ip::udp::resolver resolver(io);
    return *resolver.resolve(host, service).begin();
}

namespace {

// No process lives to see a wait of a century: a longer configured one means never and is held here, where a
// time point plus the wait still is one. The two waits that the back-off doubles are held lower by the largest
// factor it applies.
constexpr std::chrono::milliseconds longest_wait = std::chrono::hours(24 * 365 * 100);

struct duration_key
{
    const char* name = nullptr;
    std::chrono::milliseconds config::* member = nullptr;
    bool doubled = false; // the base of a back-off
};

// The longest value of the key that is not "never" (see longest_wait).
std::chrono::milliseconds longest_of(const duration_key& key, const config& c)
{
    return key.doubled ? longest_wait / backoff_factor(c.max_backoff_doublings) : longest_wait;
}

// The duration keys the library waits for (the reserved ones are not read).
constexpr std::array<duration_key, 5> duration_keys{
    {
        { .name = "peer_heartbeat_delay", .member = &config::peer_heartbeat_delay, .doubled = true },
        { .name = "confirmation_repeat_delay", .member = &config::confirmation_repeat_delay, .doubled = true },
        { .name = "peer_heartbeat_timeout", .member = &config::peer_heartbeat_timeout },
        { .name = "packet_retransmission_timeout", .member = &config::packet_retransmission_timeout, .doubled = true },
        { .name = "reassembly_timeout", .member = &config::reassembly_timeout },
    },
};

// The most datagram slots a thread can be given.
constexpr size_t most_slots = 65536;
constexpr size_t most_peers = 65536;
// The most datagrams of one kind for one peer in one round.
constexpr size_t most_datagrams_per_peer = 65536;
// The whole of a share given in percent.
constexpr size_t most_percent = 100;
// The most received datagrams a packet filter can be let to hold back.
constexpr size_t most_held_datagrams = size_t{ 1 } << 24U;
// The most doublings of a back-off: a wait of 2^16 times its base.
constexpr uint32_t most_backoff_doublings = 16;

// The longest pause, sleep or spin of the engine, and the longest interval the rule of its sends compares with.
constexpr std::chrono::microseconds longest_pause{ 10'000 };
constexpr std::chrono::microseconds longest_send_interval{ 1'000'000 };

// The keys that size the datagram slots and bound what is done in one round, with the ends of their ranges.
struct ranged_key
{
    const char* name = nullptr;
    size_t config::* member = nullptr;
    size_t least = 0;
    size_t most = 0;
};

constexpr std::array ranged_keys{
    ranged_key{ .name = "max_peers", .member = &config::max_peers, .least = 1, .most = most_peers },
    ranged_key{ .name = "receive_slots", .member = &config::receive_slots, .least = 1, .most = most_slots },
    ranged_key{ .name = "send_slots", .member = &config::send_slots, .least = 1, .most = most_slots },
    ranged_key{
        .name = "max_data_datagrams_per_peer",
        .member = &config::max_data_datagrams_per_peer,
        .least = 1,
        .most = most_datagrams_per_peer,
    },
    ranged_key{ .name = "block_share_percent", .member = &config::block_share_percent, .least = 1, .most = most_percent },
    ranged_key{
        .name = "send_wait_min_datagrams",
        .member = &config::send_wait_min_datagrams,
        .least = 1,
        .most = most_datagrams_per_peer,
    },
    ranged_key{
        .name = "max_confirmation_datagrams_per_peer",
        .member = &config::max_confirmation_datagrams_per_peer,
        .least = 1,
        .most = most_datagrams_per_peer,
    },
    ranged_key{
        .name = "max_closing_datagrams_per_peer",
        .member = &config::max_closing_datagrams_per_peer,
        .least = 1,
        .most = most_datagrams_per_peer,
    },
    ranged_key{
        .name = "max_rx_held_datagrams",
        .member = &config::max_rx_held_datagrams,
        .least = 1,
        .most = most_held_datagrams,
    },
    ranged_key{
        .name = "confirmation_hold_percent",
        .member = &config::confirmation_hold_percent,
        .least = 0,
        .most = most_percent,
    },
};

// Checks a configuration and returns it with the derived defaults filled in.
config validated(config c)
{
    const auto* const refused = std::ranges::find_if(
        ranged_keys, [&c](const ranged_key& key) { return c.*key.member < key.least || c.*key.member > key.most; });
    if (refused != ranged_keys.end()) {
        throw std::invalid_argument("mdp::config::" + std::string(refused->name) + ": must be " +
                                    std::to_string(refused->least) + " to " + std::to_string(refused->most));
    }
    if (c.send_wait_pause.count() < 0 || c.send_wait_pause > longest_pause) {
        throw std::invalid_argument("mdp::config::send_wait_pause: must be 0us to 10ms");
    }
    if (c.receive_gather_pause.count() < 0 || c.receive_gather_pause > longest_pause) {
        throw std::invalid_argument("mdp::config::receive_gather_pause: must be 0us to 10ms");
    }
    if (c.engine_spin.count() < 0 || c.engine_spin > longest_pause) {
        throw std::invalid_argument("mdp::config::engine_spin: must be 0us to 10ms");
    }
    if (c.send_wait_interval.count() < 0 || c.send_wait_interval > longest_send_interval) {
        throw std::invalid_argument("mdp::config::send_wait_interval: must be 0us to 1s");
    }
    if (c.max_backoff_doublings > most_backoff_doublings) {
        throw std::invalid_argument("mdp::config::max_backoff_doublings: must be 0 to " +
                                    std::to_string(most_backoff_doublings));
    }
    if (!c.listen.address().is_v4()) {
        throw std::invalid_argument("mdp::config::listen: only IPv4 is supported");
    }
    if (!valid_block_size(c.block_size)) {
        throw std::invalid_argument("mdp::config::block_size: must be 1024, 4096 or 8192");
    }
    const size_t largest = max_message_size_for(c.block_size);
    if (c.max_message_size > largest) {
        throw std::invalid_argument("mdp::config::max_message_size: at most " + std::to_string(largest) + " for block_size " +
                                    std::to_string(c.block_size));
    }
    c.max_message_size = c.message_size_limit();
    if (c.max_reassembly_bytes != 0 && c.max_reassembly_bytes < c.max_message_size) {
        throw std::invalid_argument("mdp::config::max_reassembly_bytes: at least max_message_size (" +
                                    std::to_string(c.max_message_size) + ")");
    }
    c.max_reassembly_bytes = c.reassembly_limit();
    if (c.max_incomplete_messages == 0) {
        throw std::invalid_argument("mdp::config: max_incomplete_messages must be at least 1");
    }
    if (c.reassembly_timeout.count() <= 0) {
        throw std::invalid_argument("mdp::config: reassembly_timeout must be positive");
    }
    if (c.max_enqueued_messages == 0 || c.max_tracked_messages == 0 || c.max_pending_events == 0) {
        throw std::invalid_argument("mdp::config: queue limits must be at least 1");
    }
    if (c.max_enqueued_packets == 0 || c.max_rx_queue == 0) {
        throw std::invalid_argument("mdp::config: queue limits must be at least 1");
    }
    if (c.peer_heartbeat_delay.count() <= 0 || c.packet_retransmission_timeout.count() <= 0 ||
        c.peer_heartbeat_timeout.count() <= 0) {
        throw std::invalid_argument("mdp::config: heartbeat delay, retransmission timeout and heartbeat timeout must be "
                                    "positive");
    }
    for (const auto& key : duration_keys) {
        c.*key.member = std::min(c.*key.member, longest_of(key, c));
    }
    return c;
}

constexpr size_t largest_socket_buffer = size_t{ 1 } << 30U; // a larger configured socket buffer is asked for as this

// The length of the delivery queue above which confirmations are held back (config::confirmation_hold_percent), in two
// steps so that no length overflows.
size_t hold_mark(const config& c)
{
    if (c.confirmation_hold_percent == 0) {
        return std::numeric_limits<size_t>::max();
    }
    return (c.max_rx_queue / most_percent * c.confirmation_hold_percent) +
           (c.max_rx_queue % most_percent * c.confirmation_hold_percent / most_percent);
}

// The keys the plan lowers when the memory is small (a larger message that the limit cannot hold).
config planned(config c)
{
    const memory_plan p = plan_memory(c);
    c.max_message_size = p.max_message_size;
    c.max_reassembly_bytes = p.reassembly_bytes;
    return c;
}

int clamp_buffer(size_t n)
{
    return static_cast<int>(std::min(n, largest_socket_buffer));
}

} // namespace

context::impl::impl(config c) :
    cfg(planned(validated(std::move(c)))), plan(plan_memory(cfg)), mem(plan),
    slots(mem.slot_area, mem.slot_list, plan.slot_stride, plan.slots, plan.peers, plan.slots_guaranteed),
    env(mem.units, mem.nodes, mem.large, slots, mem.send_blocks, mem.reassembly_blocks, plan), incarnation(mint_incarnation()),
    sock(io), recovery(cfg.recovery_histograms ? std::make_unique<recovery_set>() : nullptr), rstate(cfg), sstate(cfg, plan),
    budget(std::make_shared<reassembly_budget>(cfg.max_reassembly_bytes, cfg.max_incomplete_messages)),
    peers(cfg, budget, incarnation, recovery.get(), env), delivery(&mem.delivery_ring, plan.delivery_entries),
    blocks_of_delivery(mem.delivery_chunks, plan.delivery_chunks, cfg.block_size, std::pmr::get_default_resource()),
    hold_above(hold_mark(cfg)), events(&mem.event_ring, plan.event_entries)
{
    if (cfg.latency_histograms) {
        latency = std::make_unique<latency_set>();
    }
    if (cfg.message_trace_capacity > 0) {
        trace = std::make_unique<trace_ring>(cfg.message_trace_capacity);
    }
    stamp_received = latency || trace;
    sock.open(cfg.listen.protocol());
    {
        // IP never fragments a datagram of ours: one above the path MTU fails with EMSGSIZE.
        int mode = IP_PMTUDISC_DO;
        if (::setsockopt(sock.native_handle(), IPPROTO_IP, IP_MTU_DISCOVER, &mode, sizeof(mode)) != 0) {
            throw std::system_error(errno, std::generic_category(), "setsockopt(IP_MTU_DISCOVER)");
        }
    }
    sock.bind(cfg.listen);
    local = sock.local_endpoint();
    sock.set_option(asio::ip::udp::socket::receive_buffer_size(clamp_buffer(cfg.socket_receive_buffer)));
    sock.set_option(asio::ip::udp::socket::send_buffer_size(clamp_buffer(cfg.socket_send_buffer)));
    {
        // Read back what the kernel accepted: Linux caps a request at net.core.rmem_max /
        // wmem_max without an error. (getsockopt() reports twice the accepted size on Linux;
        // Asio's get_option() halves it back.)
        asio::ip::udp::socket::receive_buffer_size rb;
        sock.get_option(rb);
        socket_sizes.socket_receive_buffer = static_cast<uint64_t>(rb.value());
        asio::ip::udp::socket::send_buffer_size sb;
        sock.get_option(sb);
        socket_sizes.socket_send_buffer = static_cast<uint64_t>(sb.value());
    }
    socket_sizes.max_datagram_on_wire = max_datagram_on_wire(cfg.block_size);
    if (sstate.segmentation) {
        // A kernel without UDP_SEGMENT would send a joined message as one datagram: ask before the first one.
        const int none = 0;
        sstate.segmentation = ::setsockopt(sock.native_handle(), IPPROTO_UDP, UDP_SEGMENT, &none, sizeof(none)) == 0;
    }
    auto base = cfg.log.logger;
    if (!base) {
        base = std::make_shared<spdlog::logger>("", std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
    }
    log = base->clone(to_string(local));
    log->set_level(cfg.log.level);
    if (rstate.coalescing) {
        const int on = 1;
        if (::setsockopt(sock.native_handle(), IPPROTO_UDP, UDP_GRO, &on, sizeof(on)) != 0) {
            SPDLOG_LOGGER_WARN(log,
                               "[socket] receive_coalescing: the kernel does not take UDP_GRO, datagrams arrive one by one");
        }
    }
    for (const auto& key : duration_keys) {
        if (cfg.*key.member == longest_of(key, cfg)) {
            SPDLOG_LOGGER_WARN(log, "[context] {}: {}ms and longer count as never", key.name, longest_of(key, cfg).count());
        }
    }
    // The interface the context is bound to must carry the largest datagram: otherwise the
    // context cannot work at all.
    if (auto mtu = lookup_mtu(std::nullopt)) {
        socket_sizes.interface_mtu = *mtu;
        if (!datagram_fits_mtu(*mtu, cfg.block_size)) {
            const std::string text = "the largest datagram is " + std::to_string(max_datagram_on_wire(cfg.block_size)) +
                                     " bytes (block_size " + std::to_string(cfg.block_size) + ", " +
                                     std::to_string(datagram_header_size) + " header, " + std::to_string(ip_udp_header_size) +
                                     " IPv4 and UDP) but the MTU of " + to_string(local) + " is " + std::to_string(*mtu) +
                                     ": IP would fragment it, which is refused; use a smaller block_size or raise the MTU";
            SPDLOG_LOGGER_ERROR(log, "[context] {}", text);
            throw mtu_error("mdp::context: " + text, *mtu, max_datagram_on_wire(cfg.block_size));
        }
    }
    if (auto want = static_cast<uint64_t>(clamp_buffer(cfg.socket_receive_buffer)), got = socket_sizes.socket_receive_buffer;
        got < want) {
        SPDLOG_LOGGER_WARN(log,
                           "[socket] receive buffer: {} bytes configured, the kernel accepted {} (capped by "
                           "net.core.rmem_max); datagrams that do not fit are dropped by the kernel, unseen by the "
                           "statistics",
                           want,
                           got);
    }
    if (auto want = static_cast<uint64_t>(clamp_buffer(cfg.socket_send_buffer)), got = socket_sizes.socket_send_buffer;
        got < want) {
        SPDLOG_LOGGER_WARN(log,
                           "[socket] send buffer: {} bytes configured, the kernel accepted {} (capped by "
                           "net.core.wmem_max)",
                           want,
                           got);
    }
    const uint32_t longest_factor = backoff_factor(cfg.max_backoff_doublings);
    if (cfg.reassembly_timeout < longest_factor * cfg.packet_retransmission_timeout) {
        SPDLOG_LOGGER_WARN(log,
                           "[context] reassembly_timeout ({}ms) is below {} times packet_retransmission_timeout ({}ms): "
                           "a large message that stalls that long may not complete",
                           cfg.reassembly_timeout.count(),
                           longest_factor,
                           cfg.packet_retransmission_timeout.count());
    }
}

std::optional<size_t> context::impl::lookup_mtu(const std::optional<endpoint>& remote) const
{
    if (cfg.mtu_source) {
        return cfg.mtu_source(local, remote);
    }
    return remote ? system_route_mtu(*remote) : system_interface_mtu(local);
}

void context::impl::note_peer_refused(mdp_peer& peer, size_t mtu, const char* how)
{
    count_peer_refused(peer);
    log_peer_refused(peer, mtu, how);
}

void context::impl::count_peer_refused(mdp_peer& peer)
{
    add_unlocked(peer.ctrs.peers_refused_mtu);
    add_unlocked(ctrs.peers_refused_mtu);
}

void context::impl::log_peer_refused(const mdp_peer& peer, size_t mtu, const char* how)
{
    SPDLOG_LOGGER_ERROR(
        log,
        "[peers] peer {} refused for data ({}): the largest datagram is {} bytes (block_size {}) but the MTU of the "
        "path is {}; nothing is sent to it",
        to_string(peer.addr),
        how,
        max_datagram_on_wire(cfg.block_size),
        cfg.block_size,
        mtu);
}

std::optional<size_t> context::impl::check_new_peer(mdp_peer& peer)
{
    auto mtu = lookup_mtu(peer.addr);
    peer.path_mtu.store(mtu.value_or(0), std::memory_order_relaxed);
    if (!mtu || datagram_fits_mtu(*mtu, cfg.block_size)) {
        return std::nullopt;
    }
    peer.mtu_refused.store(true, std::memory_order_relaxed);
    count_peer_refused(peer);
    return mtu;
}

void context::impl::push_event(event_type type, peer_id peer, msg_id id)
{
    if (events.size() >= cfg.max_pending_events) {
        // The one case in which the producer takes the consumers' lock: it removes the oldest itself.
        std::scoped_lock lock(ev.mutex);
        while (events.size() >= cfg.max_pending_events && events.front() != nullptr) {
            events.pop();
            if (!events_overflow_warned) {
                events_overflow_warned = true;
                SPDLOG_LOGGER_WARN(log, "[events] events are not polled fast enough: dropping the oldest");
            }
        }
    }
    [[maybe_unused]] const bool pushed = events.push({ .type = type, .peer = peer, .id = id }); // room was made above
}

bool context::impl::delivery_has_room(size_t bytes)
{
#ifdef MDP_MUTATIONS
    if (mutation::active("leak_buffer")) {
        const size_t n = std::max<size_t>(bytes, 4096);
        std::byte* leaked = new std::byte[n];
        std::memset(leaked, 0xA5, n);
        asm volatile("" : : "r"(leaked) : "memory"); // the buffer is never freed and never optimised away
    }
#else
    static_cast<void>(bytes);
#endif
    if (delivery.size() >= cfg.max_rx_queue) {
        if (!rx_full_warned) {
            rx_full_warned = true;
            SPDLOG_LOGGER_WARN(log, "[receiver] received messages are not consumed fast enough: dropping unconfirmed");
        }
        return false;
    }
    return true;
}

void context::impl::queue_delivery(mdp_peer& peer, rx_entry entry)
{
    peer.delivery_in.store(peer.delivery_in.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    entry.peer = &peer;
    if (stamp_received) {
        entry.entered = rstate.now();
    }
    [[maybe_unused]] const bool pushed = delivery.push(entry); // delivery_has_room() saw to the room
}

bool context::impl::deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, std::span<const std::byte> payload)
{
    if (!delivery_has_room(payload.size())) {
        return false;
    }
    const delivery_blocks::block at = blocks_of_delivery.place(payload.size());
    if (at.data == nullptr) { // the plan makes enough chunks for a full queue; this counts a defect, as a full queue
        return false;
    }
    copy_payload(env.copied_placed, payload, at.data);
    rx_entry entry;
    entry.id = id;
    entry.data = at.data;
    entry.chunk = at.chunk;
    entry.size = static_cast<uint32_t>(payload.size());
    queue_delivery(*peer, entry);
    return true;
}

bool context::impl::deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, receiver_window::block_table& table)
{
    if (!delivery_has_room(table.total)) {
        return false;
    }
    rx_entry entry;
    entry.id = id;
    entry.table = table.blocks;
    entry.blocks = table.count;
    entry.size = table.total;
    table.blocks = nullptr; // taken
    queue_delivery(*peer, entry);
    return true;
}

void context::impl::give_back(rx_entry& entry)
{
    if (entry.table != nullptr) {
        mem.reassembly_blocks.give(entry.table, entry.blocks, 0);
        mem.large.deallocate(static_cast<void*>(entry.table), entry.blocks * sizeof(std::byte*), alignof(std::byte*));
        entry.table = nullptr;
    }
}

// NOLINTNEXTLINE(readability-make-member-function-const): it records into the instance through pointers
void context::impl::time_outcome(mdp_peer& peer, const sender_window::event& e, record_kind kind, time_point now)
{
    if (latency && kind == record_kind::confirmed) {
        for (latency_set* set : { latency.get(), peer.latency.get() }) {
            set->record(latency_kind::queue_wait, e.first_tx - e.queued_at);
            set->record(latency_kind::confirm, now - e.queued_at);
            set->record(latency_kind::network, now - e.first_tx);
        }
    }
    if (trace) {
        trace->record({
            .kind = kind,
            .peer = peer.id,
            .id = e.id,
            .size = e.size,
            .sent_ns = to_ns(e.queued_at),
            .first_tx_ns = e.first_tx == time_point{} ? 0 : to_ns(e.first_tx),
            .end_ns = to_ns(now),
        });
    }
}

void context::impl::publish_events(mdp_peer& peer, std::span<const sender_window::event> ended, time_point now)
{
    // The ends of committed messages go to the peer's completion queue as ranges, those of send() to the events.
    completion range;
    bool reported = false;
    const auto report = [&](event_type type, const sender_window::event& e) {
        if (!e.batch) {
            push_event(type, peer.id, e.id);
            return;
        }
        if (range.count != 0 && (range.outcome != type || range.first + range.count != e.id)) {
            [[maybe_unused]] const bool pushed = peer.completions.push(range); // as many places as messages
            range.count = 0;
        }
        if (range.count == 0) {
            range = { .first = e.id, .count = 0, .outcome = type };
            reported = true;
        }
        range.count++;
    };
    for (const auto& e : ended) {
        if (recovery && peer.recovery) {
            recovery->retry_count(e.retries);
            peer.recovery->retry_count(e.retries);
        }
        switch (e.kind) {
            case sender_window::event_kind::delivered:
                add(peer.ctrs.messages_confirmed);
                add(ctrs.messages_confirmed);
                time_outcome(peer, e, record_kind::confirmed, now);
#ifdef MDP_MUTATIONS
                if (mutation::active("stall_drain") && e.id % 100 == 0) {
                    break; // the application is never told: what it waits for never comes
                }
#endif
                report(event_type::delivered, e);
                break;
            case sender_window::event_kind::timeout:
                add(peer.ctrs.messages_timed_out);
                add(ctrs.messages_timed_out);
                time_outcome(peer, e, record_kind::timed_out, now);
                SPDLOG_LOGGER_DEBUG(log, "[sender] message {} to {} timed out: outcome unknown", e.id, to_string(peer.addr));
                report(event_type::timeout, e);
                break;
            case sender_window::event_kind::peer_restarted:
                add(peer.ctrs.messages_peer_restarted);
                add(ctrs.messages_peer_restarted);
                time_outcome(peer, e, record_kind::peer_restarted, now);
                report(event_type::peer_restarted, e);
                break;
            case sender_window::event_kind::refused_by_peer:
                add(peer.ctrs.messages_refused_by_peer);
                add(ctrs.messages_refused_by_peer);
                time_outcome(peer, e, record_kind::refused_by_peer, now);
                SPDLOG_LOGGER_DEBUG(log, "[sender] message {} to {} refused: the peer is closing", e.id, to_string(peer.addr));
                report(event_type::refused_by_peer, e);
                break;
            case sender_window::event_kind::datagram_exceeds_mtu:
                add(peer.ctrs.messages_datagram_exceeds_mtu);
                add(ctrs.messages_datagram_exceeds_mtu);
                time_outcome(peer, e, record_kind::datagram_exceeds_mtu, now);
                report(event_type::datagram_exceeds_mtu, e);
                break;
        }
    }
    if (reported) {
        [[maybe_unused]] const bool pushed = peer.completions.push(range);
        peer.done.notify();
    }
}

void context::impl::note_anomalies(mdp_peer& peer)
{
    uint64_t n = peer.take_anomalies();
    if (n != 0U) {
        add(peer.ctrs.window_anomalies, n);
        add(ctrs.window_anomalies, n);
        SPDLOG_LOGGER_WARN(log,
                           "[sender] peer {}: message ids or watermark went backwards ({} times); nothing is claimed",
                           to_string(peer.addr),
                           n);
    }
}

void context::impl::request_stop()
{
    stop_flag.store(true, std::memory_order_seq_cst);
    peers.seal();
    wake.notify_stop();
    // Wake the threads blocked in receive(), take(), poll_events() and completed().
    rx.notify_all();
    ev.notify_all();
    for (const auto& peer : peers.get_all_peers()) {
        peer->done.notify_all();
    }
    // Ends a send that waits for room in the socket.
    ::shutdown(sock.native_handle(), SHUT_RDWR);
}

void context::impl::fail(error e)
{
    {
        std::scoped_lock lock(error_mutex);
        if (first_error) {
            return;
        }
        first_error = e;
    }
    SPDLOG_LOGGER_ERROR(log, "[context] {}", e.message);
    request_stop();
    if (cfg.on_error) {
        engine.outside([&] { cfg.on_error(e); });
    }
}

context::context(config cfg) : impl_(std::make_shared<impl>(std::move(cfg))) {}

context::~context()
{
    stop();
    // Messages that were never sent hold their peer's record (the blocks of a larger message do): they are let go of here, or
    // the record and what it holds would stay for ever.
    for (const auto& peer : impl_->peers.get_all_peers()) {
        peer->release_messages();
    }
    // The objects of mdp/batch.h may keep the instance's memory: the socket goes with the context.
    asio::error_code ec;
    // NOLINTNEXTLINE(bugprone-unused-return-value): nothing can be done about an error of closing
    (void)impl_->sock.close(ec);
}

namespace {

// Names a library thread and pins it to `cpu` (-1: not pinned).
void place_thread(std::thread& t, const char* name, int cpu)
{
    pthread_setname_np(t.native_handle(), name);
    if (cpu < 0) {
        return;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    if (cpu >= CPU_SETSIZE) {
        throw std::system_error(EINVAL, std::generic_category(), "cpu " + std::to_string(cpu) + " for " + name);
    }
    CPU_SET(static_cast<size_t>(cpu), &set);
    const int err = pthread_setaffinity_np(t.native_handle(), sizeof(set), &set);
    if (err != 0) {
        throw std::system_error(
            err, std::generic_category(), "pinning " + std::string(name) + " to cpu " + std::to_string(cpu));
    }
}

} // namespace

void context::start()
{
    std::scoped_lock lock(impl_->lifecycle_mutex);
    if (impl_->started || impl_->stopped) {
        throw std::logic_error("mdp::context::start(): already started or stopped");
    }

    SPDLOG_LOGGER_INFO(impl_->log,
                       "[context] starting on {}, send/recv buffer {}/{}KiB (accepted by the kernel)",
                       to_string(impl_->cfg.listen),
                       impl_->socket_sizes.socket_send_buffer / 1024,
                       impl_->socket_sizes.socket_receive_buffer / 1024);
    SPDLOG_LOGGER_INFO(impl_->log, "[context] starting the engine thread");
    impl_->engine_thread = std::thread(engine_loop, std::ref(*impl_));
    try {
        place_thread(impl_->engine_thread, "mdp-engine", impl_->cfg.engine_cpu);
    } catch (...) {
        // The socket is shut down with the thread: the context cannot be started any more.
        impl_->stopped = true;
        impl_->request_stop();
        impl_->engine_thread.join();
        throw;
    }
    impl_->started = true;
    SPDLOG_LOGGER_INFO(impl_->log, "[context] started: one engine thread");
}

bool context::impl::quiescent()
{
    const engine_lock::visit visit(engine);
    const bool lingering = closing.load(std::memory_order_acquire);
    // NOLINTNEXTLINE(readability-use-anyofallof): two conditions, written as they are explained
    for (const auto& peer : peers.get_all_peers()) {
        if (peer->blacklisted.load(std::memory_order_relaxed)) {
            continue;
        }
        if (peer->holds_unsent() || peer->swin.pending() != 0 || peer->rwin.unsent() != 0) {
            return false;
        }
        // Closing: nothing seen is incomplete, and the peer's watermark has passed every id confirmed or
        // refused to it (it has seen our last confirmations and notices).
        if (lingering && (peer->rwin.incomplete() != 0 || peer->rwin.confirmed() != 0 || peer->rwin.refused() != 0)) {
            return false;
        }
    }
    return true;
}

bool context::impl::peers_told()
{
    const engine_lock::visit visit(engine);
    return std::ranges::all_of(peers.get_all_peers(), [](const auto& peer) {
        return peer->blacklisted.load(std::memory_order_relaxed) || peer->notice_gone;
    });
}

void context::impl::begin_closing()
{
    closing.store(true, std::memory_order_release);
    // Nothing more is queued: what send() took until here is what the sequence settles.
    peers.seal();
    // Every peer is told our watermark at once; the closing notices follow from the engine.
    for (const auto& peer : peers.get_all_peers()) {
        peer->hello_due.store(true, std::memory_order_relaxed);
    }
    wake.notify();
    SPDLOG_LOGGER_INFO(log, "[context] stopping: no new peers or message ids are taken, the peers are told");
}

void context::impl::hand_out(const rx_entry& entry, uint64_t size, time_point& now)
{
    // The queue is filled while it is read: a message that came after `now` was taken is read after a new look at the
    // clock, so that no record of it ends before it began.
    if (stamp_received && now < entry.entered) {
        now = std::chrono::steady_clock::now();
    }
    add(entry.peer->ctrs.messages_delivered);
    add(ctrs.messages_delivered);
    if (latency) {
        const auto wait = now - entry.entered;
        latency->record(latency_kind::receive_wait, wait);
        entry.peer->latency->record(latency_kind::receive_wait, wait);
    }
    if (trace) {
        trace->record({
            .kind = record_kind::received,
            .peer = entry.peer->id,
            .id = entry.id,
            .size = size,
            .sent_ns = to_ns(entry.entered),
            .first_tx_ns = 0,
            .end_ns = to_ns(now),
        });
    }
}

void context::impl::peer_run::end()
{
    if (peer != nullptr) {
        peer->delivery_out.fetch_add(entries, std::memory_order_release);
        peer = nullptr;
        entries = 0;
    }
}

size_t context::impl::pop_done(peer_run& last)
{
    size_t popped = 0;
    for (const rx_entry* e = delivery.front(); e != nullptr && e->done; e = delivery.front()) {
        if (e->data != nullptr) {
            blocks_of_delivery.done(e->chunk);
        }
        if (e->peer != last.peer) {
            last.end();
            last.peer = e->peer;
        }
        last.entries++;
        delivery.pop();
        popped++;
    }
    return popped;
}

void context::impl::popped_down(size_t popped) const
{
    const size_t waiting = delivery.size();
    if (waiting <= hold_above && waiting + popped > hold_above) {
        wake.notify();
    }
}

uint64_t context::impl::drop_unread()
{
    uint64_t left = 0;
    {
        std::scoped_lock lock(rx.mutex);
        // What a batch_receiver holds stays: it was handed out. The rest is popped when everything before it is.
        while (rx_entry* e = delivery.peek()) {
            add(e->peer->ctrs.messages_dropped_at_stop);
            add(ctrs.messages_dropped_at_stop);
            give_back(*e);
            e->done = true;
            delivery.pass();
            left++;
        }
        peer_run last;
        pop_done(last);
        last.end();
    }
    if (left != 0) {
        SPDLOG_LOGGER_WARN(
            log,
            "[context] stop: {} confirmed message(s) were not taken by the application with receive() or take() in time "
            "and are dropped (counted in messages_dropped_at_stop)",
            left);
    }
    return left;
}

bool context::stop(std::chrono::milliseconds drain_timeout)
{
    return stop(drain_timeout, drain_timeout);
}

bool context::stop(std::chrono::milliseconds network_timeout, std::chrono::milliseconds application_timeout)
{
    std::scoped_lock lock(impl_->lifecycle_mutex);
    impl& in = *impl_;
    // The sequence of "Stopping" in context.h; without a budget the engine stops at once.
    const bool sequence =
        (network_timeout.count() > 0 || application_timeout.count() > 0) && in.started && !in.stopped && !in.stopping();
    uint64_t dropped = 0;
    bool network_clean = false;
    if (sequence) {
        // 1. Closing, 2. the network part: until nothing seen is incomplete, nothing owed is pending, every peer saw the
        // last confirmations and was sent a closing notice, or the budget ends.
        in.begin_closing();
        const auto end = std::chrono::steady_clock::now() + network_timeout;
        while (std::chrono::steady_clock::now() < end && !in.stopping() && !(in.quiescent() && in.peers_told())) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        // What the application takes from now on is not announced to the senders (the socket closes next).
        // A network budget of 0 asked for no wait: that no notice has left yet is then not something left over.
        network_clean = in.quiescent() && (network_timeout.count() == 0 || in.peers_told());
    }
    in.stopped = true;
    in.request_stop();
    if (in.engine_thread.joinable()) {
        in.engine_thread.join();
    }
    if (sequence) {
        // The socket is closed: the kernel drops what arrives from now on.
        asio::error_code ec;
        // NOLINTNEXTLINE(bugprone-unused-return-value): nothing can be done about an error of closing at stop
        (void)in.sock.close(ec);
        SPDLOG_LOGGER_INFO(in.log, "[context] stop: network closed, waiting for the application to take the received messages");
        // 3. The application part: until receive() or take() has every queued message, or the budget ends; the rest is
        // dropped.
        {
            std::unique_lock<std::mutex> rx_lock(in.rx.mutex);
            in.rx_drained_cv.wait_for(rx_lock, application_timeout, [&] { return in.delivery.unpassed() == 0; });
        }
        dropped = in.drop_unread();
    }
    return (sequence ? network_clean : in.quiescent()) && dropped == 0;
}

endpoint context::local_endpoint() const
{
    return impl_->local;
}

uint64_t context::incarnation() const
{
    return impl_->incarnation;
}

bool context::failed() const
{
    std::scoped_lock lock(impl_->error_mutex);
    return impl_->first_error.has_value();
}

std::optional<error> context::last_error() const
{
    std::scoped_lock lock(impl_->error_mutex);
    return impl_->first_error;
}

memory_stats context::impl::memory_snapshot() const
{
    memory_stats m;
    const size_t slots_used = slots.used();
    const size_t nodes_used = mem.node_arena.used();
    m.limit_bytes = cfg.memory_limit;
    m.region_bytes = mem.region.size();
    m.start_ns = static_cast<uint64_t>(mem.region.populate_time().count());
    m.peers_max = plan.peers;
    m.peers_in_use = mem.units.in_use();
    m.peers_high_water = mem.units.high_water();
    m.peer_unit_bytes = plan.peer_unit_bytes;
    m.max_message_size = plan.max_message_size;
    m.max_send_message_size = plan.max_send_message_size;
    m.span = plan.span;
    m.slots = plan.slots;
    m.slots_in_use = slots_used;
    m.slots_high_water = slots.high_water();
    m.slots_refused = slots.refusals();
    m.block_bytes = plan.block_stride;
    m.blocks_send = plan.send_blocks;
    m.blocks_send_in_use = mem.send_blocks.used();
    m.blocks_send_high_water = mem.send_blocks.high_water();
    m.blocks_send_refused = mem.send_blocks.refusals();
    m.blocks_reassembly = plan.reassembly_blocks;
    m.blocks_reassembly_in_use = mem.reassembly_blocks.used();
    m.blocks_reassembly_high_water = mem.reassembly_blocks.high_water();
    m.blocks_reassembly_refused = mem.reassembly_blocks.refusals();
    m.records_bytes = mem.large.size();
    m.records_in_use = mem.large.in_use();
    m.records_high_water = mem.large.high_water();
    m.records_refused = mem.large.refusals();
    m.nodes_bytes = plan.node_bytes;
    m.nodes_used = nodes_used;
    m.delivery_entries = plan.delivery_entries;
    m.delivery_blocks_refused = blocks_of_delivery.refusals();
    m.used_bytes = plan.delivery_bytes + plan.event_bytes + (m.peers_in_use * plan.peer_unit_bytes) +
                   (slots_used * plan.slot_stride) + ((m.blocks_send_in_use + m.blocks_reassembly_in_use) * plan.block_stride) +
                   m.records_in_use + nodes_used;
    return m;
}

stats context::stats_snapshot() const
{
    stats s;
    // The engine is held over the whole snapshot: its gauges and watermarks are read between two pieces of its work, and so
    // is what it counts, so that the totals and the figures of the peers are of one moment.
    const engine_lock::visit visit(impl_->engine);
    s.counters = impl_->ctrs.load();
    s.io = impl_->io_ctrs.load();
    s.socket = impl_->socket_sizes;
    s.recovery_histograms = impl_->recovery != nullptr;
    if (impl_->recovery) {
        s.recovery = impl_->recovery->summary();
    }
    s.latency_histograms = impl_->latency != nullptr;
    if (impl_->latency) {
        s.latency = impl_->latency->summary();
    }
    if (impl_->trace) {
        s.trace = impl_->trace->summary();
    }
    s.memory = impl_->memory_snapshot();
    s.copies.placed_bytes = impl_->env.copied_placed.load(std::memory_order_relaxed);
    s.copies.out_bytes = impl_->copied_out.load(std::memory_order_relaxed);
    s.copies.linearized_bytes = impl_->copied_linearized.load(std::memory_order_relaxed);
    s.copies.in_bytes = impl_->env.copied_in_retired.load(std::memory_order_relaxed);
    for (const auto& peer : impl_->peers.get_all_peers()) {
        s.copies.in_bytes +=
            peer->copied_in.load(std::memory_order_relaxed) + peer->copied_in_blocks.load(std::memory_order_relaxed);
        s.peers.push_back(peer->stats_snapshot());
        const peer_stats& p = s.peers.back();
#define X(name, desc) s.gauges.name += p.gauges.name;
        MDP_GAUGES(X)
#undef X
    }

    s.peer_count = s.peers.size();
    return s;
}

size_t context::message_trace(std::vector<message_record>& out) const
{
    return impl_->trace ? impl_->trace->read(out) : 0;
}

size_t context::peer_count() const
{
    return impl_->peers.size();
}

} // namespace mdp
