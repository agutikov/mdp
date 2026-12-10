// Who may use the file (boilerplate: the rule of the application, no MDP call): the first address that asks owns it, any
// number of its ports are connections of that one client, and it is free again when the server has seen all of them silent.
#pragma once

#include "mdp/config.h"

#include <cstdio>
#include <optional>

namespace blockfile {

class owner
{
public:
    // Whether `address` may use the file; `claim`: a free file goes to it.
    bool allows(const asio::ip::address& address, bool claim)
    {
        if (!address_ && claim) {
            address_ = address;
            std::printf("owned by %s\n", address.to_string().c_str());
            std::fflush(stdout);
        }
        return address_ == address;
    }

    bool taken() const { return address_.has_value(); }

    void release()
    {
        std::printf("released by %s\n", address_->to_string().c_str());
        std::fflush(stdout);
        address_.reset();
    }

private:
    std::optional<asio::ip::address> address_;
};

} // namespace blockfile
