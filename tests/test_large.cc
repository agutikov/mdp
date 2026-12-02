// Messages larger than one packet over loopback, through seeded packet filters
// (loss, duplication, reordering): every size against every loss rate and
// several datagram sizes; each case is held to the oracle and the payload is
// verified byte for byte. The gate runs the reduced grid; `--heavy` the full one
// (up to 64 MiB). `--case <size> <loss%> <max_packet_size>` runs one case.
#include "lossy_harness.h"

#include <cstdlib>
#include <cstring>

static lossy::test_case make_case(size_t size, double loss, size_t packet, int messages, uint64_t seed)
{
    lossy::test_case c;
    char name[96];
    std::snprintf(name, sizeof(name), "size %zu loss %g%% packet %zu", size, loss * 100, packet);
    c.name = name;
    c.loss = loss;
    c.messages = messages;
    c.fixed_size = size;
    c.max_size = size;
    c.seed = seed;
    c.delivered_repeats = 8;
    c.config = "max_packet_size=" + std::to_string(packet) +
               "\nmax_message_size=" + std::to_string(std::max<size_t>(size, 1 << 20)) +
               "\nmax_reassembly_bytes=" + std::to_string(std::max<size_t>(size * 2, 64 << 20)) + "\n";
    return c;
}

int main(int argc, char** argv)
{
    std::vector<lossy::test_case> cases;
    uint64_t seed = 1000;
    if (argc > 4 && std::strcmp(argv[1], "--case") == 0) {
        cases.push_back(make_case(
            std::strtoull(argv[2], nullptr, 10), std::atof(argv[3]) / 100, std::strtoull(argv[4], nullptr, 10), 3, 1));
    } else {
        bool heavy = argc > 1 && std::strcmp(argv[1], "--heavy") == 0;
        std::vector<size_t> sizes = { 64, 1024, 64 << 10, 1 << 20, 4 << 20 };
        if (heavy) {
            sizes.push_back(64u << 20);
        }
        const double losses[] = { 0, 0.01, 0.10, 0.30 };
        for (size_t size : sizes) {
            for (double loss : losses) {
                // the gate runs the large sizes at the extreme losses only
                if (!heavy && size >= (1 << 20) && loss != 0 && loss != 0.30) {
                    continue;
                }
                int messages = size >= (4 << 20) ? 2 : (size >= (1 << 20) ? 4 : (size >= (64 << 10) ? 10 : 50));
                if (size >= (64u << 20)) {
                    messages = 1;
                }
                cases.push_back(make_case(size, loss, 1500, messages, seed++));
            }
        }
        // datagram sizes: 576, 1500 (above) and 9000
        for (size_t packet : { size_t(576), size_t(9000) }) {
            for (size_t size : { size_t(64 << 10), size_t(1 << 20) }) {
                cases.push_back(make_case(size, 0.10, packet, 4, seed++));
            }
        }
        if (heavy) {
            for (size_t packet : { size_t(576), size_t(9000) }) {
                cases.push_back(make_case(4 << 20, 0.30, packet, 2, seed++));
            }
        }
    }
    for (auto& c : cases) {
        auto o = lossy::run(c);
        std::printf("%s%s\n", o.ok ? "" : "FAILED ", o.summary.c_str());
        std::fflush(stdout);
    }
    return CHECK_RESULT();
}
