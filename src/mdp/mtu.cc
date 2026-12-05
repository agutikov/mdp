#include "mtu.h"

#include "mdp/config.h"

#include <cstring>
#include <ifaddrs.h>
#include <memory>
#include <net/if.h>
#include <netinet/in.h>
#include <optional>
#include <string>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace mdp {

namespace {

// Closes a descriptor at the end of the scope.
struct fd_guard
{
    int fd;
    explicit fd_guard(int f) : fd(f) {}
    ~fd_guard()
    {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    fd_guard(const fd_guard&) = delete;
    fd_guard& operator=(const fd_guard&) = delete;
    fd_guard(fd_guard&&) = delete;
    fd_guard& operator=(fd_guard&&) = delete;
};

} // namespace

std::optional<size_t> system_interface_mtu(const endpoint& address)
{
    if (!address.address().is_v4() || address.address().is_unspecified()) {
        return std::nullopt;
    }
    const auto wanted = address.address().to_v4().to_bytes();
    ifaddrs* first = nullptr;
    if (::getifaddrs(&first) != 0) {
        return std::nullopt;
    }
    const std::unique_ptr<ifaddrs, decltype(&::freeifaddrs)> list(first, &::freeifaddrs);
    std::string name;
    for (const ifaddrs* a = list.get(); a != nullptr; a = a->ifa_next) {
        if (a->ifa_addr == nullptr || a->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the kernel's address records, by their family
        const auto* in = reinterpret_cast<const sockaddr_in*>(a->ifa_addr);
        if (std::memcmp(&in->sin_addr, wanted.data(), wanted.size()) == 0) {
            name = a->ifa_name;
            break;
        }
    }
    if (name.empty() || name.size() >= IFNAMSIZ) {
        return std::nullopt;
    }
    const fd_guard s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (s.fd < 0) {
        return std::nullopt;
    }
    ifreq req{};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay): the kernel's interface
    std::memcpy(req.ifr_name, name.c_str(), name.size());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the kernel's interface
    if (::ioctl(s.fd, SIOCGIFMTU, &req) != 0 || req.ifr_mtu <= 0) {
        return std::nullopt;
    }
    return static_cast<size_t>(req.ifr_mtu);
}

std::optional<size_t> system_route_mtu(const endpoint& remote)
{
    if (!remote.address().is_v4()) {
        return std::nullopt;
    }
    const fd_guard s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (s.fd < 0) {
        return std::nullopt;
    }
    if (::connect(s.fd, remote.data(), static_cast<socklen_t>(remote.size())) != 0) {
        return std::nullopt;
    }
    int mtu = 0;
    socklen_t len = sizeof(mtu);
    if (::getsockopt(s.fd, IPPROTO_IP, IP_MTU, &mtu, &len) != 0 || mtu <= 0) {
        return std::nullopt;
    }
    return static_cast<size_t>(mtu);
}

} // namespace mdp
