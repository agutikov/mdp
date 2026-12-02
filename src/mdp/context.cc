#include "mdp/context.h"

#include "instance.h"

#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <sys/socket.h>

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

// Largest payload of one packet; larger messages need fragmentation.
constexpr size_t single_packet_payload = 1024;

const config& validated(const config& c)
{
    if (c.filter) {
        throw std::invalid_argument("mdp::config::filter: packet filters are not implemented");
    }
    if (!c.listen.address().is_v4()) {
        throw std::invalid_argument("mdp::config::listen: only IPv4 is supported");
    }
    if (c.max_message_size == 0 || c.max_message_size > single_packet_payload) {
        throw std::invalid_argument("mdp::config::max_message_size: must be 1.." + std::to_string(single_packet_payload));
    }
    if (c.max_enqueued_messages == 0 || c.max_tracked_messages == 0 || c.max_pending_events == 0) {
        throw std::invalid_argument("mdp::config: queue limits must be at least 1");
    }
    if (c.peer_heartbeat_delay.count() <= 0) {
        throw std::invalid_argument("mdp::config::peer_heartbeat_delay: must be positive");
    }
    return c;
}

int clamp_buffer(size_t n)
{
    return static_cast<int>(std::min<size_t>(n, 1u << 30));
}

} // namespace

context::impl::impl(config c) : cfg(validated(c)), sock(io), peers(cfg.peer_heartbeat_delay)
{
    sock.open(cfg.listen.protocol());
    sock.bind(cfg.listen);
    sock.set_option(asio::ip::udp::socket::receive_buffer_size(clamp_buffer(cfg.socket_receive_buffer)));
    sock.set_option(asio::ip::udp::socket::send_buffer_size(clamp_buffer(cfg.socket_send_buffer)));
    auto base = cfg.log.logger;
    if (!base) {
        base = std::make_shared<spdlog::logger>("", std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
    }
    log = base->clone(to_string(sock.local_endpoint()));
    log->set_level(cfg.log.level);
}

void context::impl::push_event(event_type type, peer_id peer, msg_id id)
{
    {
        std::lock_guard<std::mutex> lock(event_mutex);
        if (events.size() >= cfg.max_pending_events) {
            events.pop_front();
            if (!events_overflow_warned) {
                events_overflow_warned = true;
                SPDLOG_LOGGER_WARN(log, "[events] events are not polled fast enough: dropping the oldest");
            }
        }
        events.push_back({ type, peer, id });
    }
    event_cv.notify_all();
}

void context::impl::deliver(const std::shared_ptr<mdp_peer>& peer, msg_id id, std::vector<std::byte> payload)
{
    {
        std::lock_guard<std::mutex> lock(rx_mutex);
        if (peer->delivery_queue_length.load(std::memory_order_relaxed) >= cfg.max_enqueued_messages) {
            if (!peer->rx_overflow_warned.exchange(true)) {
                SPDLOG_LOGGER_WARN(log,
                                   "[peers] peer {}: received messages are not consumed fast enough: dropping",
                                   mdp::to_string(peer->addr));
            }
            return;
        }
        rx_queue.push_back({ peer, id, std::move(payload) });
        peer->delivery_queue_length.fetch_add(1, std::memory_order_relaxed);
    }
    rx_cv.notify_one();
}

void context::impl::request_stop()
{
    stop_flag.store(true, std::memory_order_release);
    // Wake the threads blocked in receive() and poll_events().
    {
        std::lock_guard<std::mutex> lock(rx_mutex);
    }
    {
        std::lock_guard<std::mutex> lock(event_mutex);
    }
    rx_cv.notify_all();
    event_cv.notify_all();
    // Wakes the receiver thread out of its blocking recvmmsg().
    ::shutdown(sock.native_handle(), SHUT_RDWR);
}

void context::impl::fail(error e)
{
    {
        std::lock_guard<std::mutex> lock(error_mutex);
        if (first_error) {
            return;
        }
        first_error = e;
    }
    SPDLOG_LOGGER_ERROR(log, "[context] {}", e.message);
    request_stop();
    if (cfg.on_error) {
        cfg.on_error(e);
    }
}

context::context(config cfg) : impl_(std::make_unique<impl>(std::move(cfg))) {}

context::~context()
{
    stop();
}

void context::start()
{
    std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
    if (impl_->started || impl_->stopped) {
        throw std::logic_error("mdp::context::start(): already started or stopped");
    }

    SPDLOG_LOGGER_INFO(impl_->log,
                       "[context] starting on {}, send/recv buffer {}/{}KiB",
                       to_string(impl_->cfg.listen),
                       impl_->cfg.socket_send_buffer / 1024,
                       impl_->cfg.socket_receive_buffer / 1024);
    SPDLOG_LOGGER_INFO(impl_->log, "[context] starting receiver thread");
    impl_->receiver_thread = std::thread(receiver_thread_loop, std::ref(*impl_));
    try {
        SPDLOG_LOGGER_INFO(impl_->log, "[context] starting sender thread");
        impl_->sender_thread = std::thread(sender_thread_loop, std::ref(*impl_));
    } catch (...) {
        impl_->request_stop();
        impl_->receiver_thread.join();
        throw;
    }
    impl_->started = true;
}

void context::stop()
{
    std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
    impl_->stopped = true;
    impl_->request_stop();
    if (impl_->receiver_thread.joinable()) {
        impl_->receiver_thread.join();
    }
    if (impl_->sender_thread.joinable()) {
        impl_->sender_thread.join();
    }
}

endpoint context::local_endpoint() const
{
    return impl_->sock.local_endpoint();
}

bool context::failed() const
{
    std::lock_guard<std::mutex> lock(impl_->error_mutex);
    return impl_->first_error.has_value();
}

std::optional<error> context::last_error() const
{
    std::lock_guard<std::mutex> lock(impl_->error_mutex);
    return impl_->first_error;
}

stats context::stats_snapshot() const
{
    stats s;
    s.counters = impl_->ctrs.load();
    s.io = impl_->io_ctrs.load();
    for (auto& peer : impl_->peers.get_all_peers()) {
        s.peers.push_back(peer->stats_snapshot());
        const peer_stats& p = s.peers.back();
#define X(name, desc) s.gauges.name += p.gauges.name;
        MDP_GAUGES(X)
#undef X
    }
    std::sort(s.peers.begin(), s.peers.end(), [](const peer_stats& a, const peer_stats& b) { return a.id < b.id; });
    s.peer_count = s.peers.size();
    return s;
}

size_t context::peer_count() const
{
    return impl_->peers.size();
}

} // namespace mdp
