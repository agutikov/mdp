// The sending half of a file copy over messages of several blocks (mdp/batch.h): each message of 1 MiB is claimed, the next
// part of the file is read into its blocks with one preadv, and it is committed. The library copies nothing of it: the bytes
// go from the page cache into the blocks the datagrams are sent from. Message n (counting from 1) holds the bytes
// from (n - 1) MiB of the file on. Exits with 0 when every message was delivered.
//
//   file_source <sink ip> <sink port> <file>
#include "mdp/batch.h"
#include "mdp/context.h"

#include <sys/stat.h>
#include <sys/uio.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

namespace {

constexpr uint64_t message_bytes = 1U << 20U;

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <sink ip> <sink port> <file>\n", argv[0]);
        return 2;
    }
    try {
        const int fd = ::open(argv[3], O_RDONLY);
        struct stat st{};
        if (fd < 0 || ::fstat(fd, &st) != 0) {
            std::perror(argv[3]);
            return 1;
        }
        const auto size = static_cast<uint64_t>(st.st_size);
        const uint64_t count = (size + message_bytes - 1) / message_bytes;

        mdp::config cfg;
        cfg.listen = mdp::resolve("127.0.0.1", "0");
        cfg.block_size = mdp::block_size_medium;
        mdp::context ctx(cfg);
        ctx.start();
        auto sender = ctx.open_sender(ctx.connect(mdp::resolve(argv[1], argv[2])));
        if (!sender) {
            return 1;
        }

        uint64_t committed = 0;
        uint64_t ended = 0;
        uint64_t delivered = 0;
        std::array<mdp::completion, 32> ranges{};
        const auto read = [&](std::chrono::milliseconds timeout) {
            const size_t n = sender->completed(ranges, timeout);
            for (size_t i = 0; i < n; i++) {
                ended += ranges[i].count;
                delivered += ranges[i].outcome == mdp::event_type::delivered ? ranges[i].count : 0;
            }
        };

        std::vector<iovec> iov;
        while (committed < count) {
            const uint64_t offset = committed * message_bytes;
            const uint64_t bytes = std::min(message_bytes, size - offset);
            mdp::claim_message_result claim = sender->claim_message(bytes);
            if (claim.status == mdp::send_status::queue_full) {
                read(std::chrono::milliseconds(100)); // room comes back with the outcomes read
                continue;
            }
            if (claim.status != mdp::send_status::ok) {
                std::fprintf(stderr, "claim_message: %s\n", mdp::to_string(claim.status));
                return 1;
            }
            iov.clear();
            for (const mdp::block_span& b : claim.claim.blocks()) {
                iov.push_back({ b.data, b.size });
            }
            // the blocks are the message: the file is read into them
            if (::preadv(fd, iov.data(), static_cast<int>(iov.size()), static_cast<off_t>(offset)) !=
                static_cast<ssize_t>(bytes)) {
                std::perror("preadv");
                return 1;
            }
            const mdp::commit_result done = sender->commit_message(claim.claim);
            if (done.status != mdp::send_status::ok) {
                std::fprintf(stderr, "commit_message: %s\n", mdp::to_string(done.status));
                return 1;
            }
            committed++;
            read(std::chrono::milliseconds(0));
        }
        while (ended < count) {
            read(std::chrono::milliseconds(100));
        }
        std::printf("delivered %llu of %llu messages (%llu bytes)\n",
                    static_cast<unsigned long long>(delivered),
                    static_cast<unsigned long long>(count),
                    static_cast<unsigned long long>(size));
        ctx.stop(std::chrono::seconds(5)); // the sink's own stop() ends when it has seen the last watermark
        return delivered == count ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "file_source: %s\n", e.what());
        return 1;
    }
}
