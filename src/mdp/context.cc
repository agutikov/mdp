#include "mdp/context.h"

#include "instance.h"

#include <algorithm>
#include <stdexcept>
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
constexpr int socket_buffer_size = 16 * 1024 * 1024;

} // namespace

context::impl::impl(config c) : cfg(std::move(c)), sock(io), log(cfg.log, "")
{
    sock.open(cfg.listen.protocol());
    sock.bind(cfg.listen);
    sock.set_option(asio::ip::udp::socket::receive_buffer_size(socket_buffer_size));
    sock.set_option(asio::ip::udp::socket::send_buffer_size(socket_buffer_size));
    sstate.load_remaining = cfg.load_messages;
    log.set_instance(to_string(sock.local_endpoint()));
}

void context::impl::request_stop()
{
    stop_flag.store(true, std::memory_order_release);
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
    MDP_LOG(log, mdp::log_level::error, "context", "%s", e.message.c_str());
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

    MDP_LOG(impl_->log,
            mdp::log_level::info,
            "context",
            "starting on %s, send/recv buffer %iKiB",
            to_string(impl_->cfg.listen).c_str(),
            socket_buffer_size / 1024);
    MDP_LOG(impl_->log, mdp::log_level::info, "context", "starting receiver thread");
    impl_->receiver_thread = std::thread(receiver_thread_loop, std::ref(*impl_));
    try {
        MDP_LOG(impl_->log, mdp::log_level::info, "context", "starting sender thread");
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
