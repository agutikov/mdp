// The oracle (tests/oracle/oracle.h) judges a reliable channel from two threads' records. The record of a send and the
// record of the receive of the same message come in either order (the receiving thread can be faster than the sending
// thread's bookkeeping): both orders are the same verdict; a message that is never recorded as sent, a payload that
// differs in either order, a message received twice and a lost one are all still found.
#include "check.h"

#include "oracle/oracle.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

static std::span<const std::byte> bytes(std::string_view s) // of a string literal: it lives as long as the program
{
    return std::as_bytes(std::span<const char>(s.data(), s.size()));
}

static bool has(const std::vector<std::string>& problems, const std::string& what)
{
    for (const auto& p : problems) {
        if (p.find(what) != std::string::npos) {
            return true;
        }
    }
    return false;
}

int main()
{
    const auto a = bytes("payload a");
    const auto b = bytes("payload b");
    {
        oracle::reliable_channel o; // sent, then received
        o.sent(0, 1, a);
        o.received(0, 1, a);
        CHECK(o.verify(true).empty());
    }
    {
        oracle::reliable_channel o; // received, then sent: the same verdict
        o.received(0, 1, a);
        o.sent(0, 1, a);
        CHECK(o.verify(true).empty());
        CHECK(o.verify(false).empty());
        CHECK_EQ(o.received_count(), 1u);
        CHECK_EQ(o.sent_count(), 1u);
    }
    {
        oracle::reliable_channel o; // received and never sent
        o.received(0, 2, a);
        CHECK(has(o.verify(true), "received a message that was never sent: peer 0 id 2"));
    }
    {
        oracle::reliable_channel o; // a payload that differs, in either order
        o.sent(0, 1, a);
        o.received(0, 1, b);
        o.received(0, 2, b);
        o.sent(0, 2, a);
        auto p = o.verify(true);
        CHECK(has(p, "payload differs from what was sent: peer 0 id 1"));
        CHECK(has(p, "payload differs from what was sent: peer 0 id 2"));
    }
    {
        oracle::reliable_channel o; // received twice, before and after the send
        o.received(0, 1, a);
        o.received(0, 1, a);
        o.sent(0, 1, a);
        o.sent(0, 2, a);
        o.received(0, 2, a);
        o.received(0, 2, a);
        auto p = o.verify(true);
        CHECK(has(p, "received twice: peer 0 id 1"));
        CHECK(has(p, "received twice: peer 0 id 2"));
    }
    {
        oracle::reliable_channel o; // lost, timed out, sent twice
        o.sent(0, 1, a);
        o.sent(0, 2, a);
        o.timed_out(0, 2);
        o.sent(0, 2, a);
        auto p = o.verify(true);
        CHECK(has(p, "lost: peer 0 id 1"));
        CHECK(!has(p, "lost: peer 0 id 2"));
        CHECK(has(p, "sent twice with the same id peer 0 id 2"));
    }
    return CHECK_RESULT();
}
