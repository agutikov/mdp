#pragma once

// MTU lookups through the system: the MTU of the interface that holds an address, and of the
// route to a remote address. The size check itself (mdp::datagram_fits_mtu) is in mdp/config.h.

#include "mdp/config.h"

#include <cstddef>
#include <optional>

namespace mdp {

// MTU of the interface that has `address` (getifaddrs, SIOCGIFMTU); nothing for the unspecified
// address or one that no interface has.
std::optional<size_t> system_interface_mtu(const endpoint& address);

// MTU of the route to `remote`: a connected UDP socket sends nothing, and IP_MTU reads the MTU of
// the route it is bound to (the path MTU the kernel knows, which an ICMP "fragmentation needed"
// lowers). Nothing when the kernel gives none (no route, an address that cannot be connected).
std::optional<size_t> system_route_mtu(const endpoint& remote);

} // namespace mdp
