// Messages larger than one block over loopback, through seeded packet filters
// (loss, duplication, reordering): every size against every loss rate and the
// three block sizes; each case is held to the oracle and the payload is
// verified byte for byte. The default is the reduced grid; `--heavy` is the full one
// (up to 64 MiB). `--case <size> <loss%> <block_size>` runs one case.
#include "lossy_harness.h"

#include <cstdlib>
#include <cstring>

static lossy::test_case make_case(size_t size, double loss, size_t block, int messages, uint64_t seed)
{
    lossy::test_case c;
    char name[96];
    std::snprintf(name, sizeof(name), "size %zu loss %g%% block %zu", size, loss * 100, block);
    c.name = name;
    c.loss = loss;
    c.messages = messages;
    c.fixed_size = size;
    c.max_size = size;
    c.seed = seed;
    // the message size limit is the size under test (at least 1 MiB); the reassembly limit leaves room for two
    const size_t limit = std::max<size_t>(size, 1 << 20);
    // A message is at most a sixteenth of memory_limit less its bitmap: the limit is the size under test, thirty-two times
    c.config = "block_size=" + std::to_string(block) +
               "\nmemory_limit=" + std::to_string(std::max<size_t>(size_t{ 1 } << 30, size * 32)) +
               "\nmax_message_size=" + std::to_string(limit) +
               "\nmax_reassembly_bytes=" + std::to_string(std::max<size_t>(limit * 2, 64 << 20)) + "\n";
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
        // 1 KiB blocks carry up to 7.9 MiB; the 64 MiB messages of the heavy grid need 4 KiB or 8 KiB blocks
        std::vector<size_t> sizes = { 64, 1024, 64 << 10, 1 << 20, 4 << 20 };
        const double losses[] = { 0, 0.01, 0.10, 0.30 };
        for (size_t size : sizes) {
            for (double loss : losses) {
                // the reduced grid has the large sizes at the extreme losses only
                if (!heavy && size >= (1 << 20) && loss != 0 && loss != 0.30) {
                    continue;
                }
                int messages = size >= (4 << 20) ? 2 : (size >= (1 << 20) ? 4 : (size >= (64 << 10) ? 10 : 50));
                cases.push_back(make_case(size, loss, 1024, messages, seed++));
            }
        }
        // the other block sizes
        for (size_t block : { size_t(4096), size_t(8192) }) {
            for (size_t size : { size_t(64 << 10), size_t(1 << 20) }) {
                cases.push_back(make_case(size, 0.10, block, 4, seed++));
            }
        }
        if (heavy) {
            for (size_t block : { size_t(4096), size_t(8192) }) {
                cases.push_back(make_case(4 << 20, 0.30, block, 2, seed++));
                for (double loss : losses) {
                    cases.push_back(make_case(64u << 20, loss, block, 1, seed++));
                }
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
