// The receiving half: takes the views of the messages of 1 MiB (mdp/batch.h) and writes each into the file at the place its
// number says with one pwritev of the library's blocks, which are the views' blocks as they are: the placement of the
// datagrams into the blocks is the only copy of the library's on this side. Message n (counting from 1) holds the bytes from
// (n - 1) MiB of the file on. Messages arrive in the order received, not in that of their numbers.
//
//   file_sink <listen ip> <listen port> <file to write> <bytes of the file>
#include "mdp/batch.h"
#include "mdp/context.h"

#include <sys/uio.h>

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
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <listen ip> <listen port> <file to write> <bytes of the file>\n", argv[0]);
        return 2;
    }
    try {
        const int fd = ::open(argv[3], O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            std::perror(argv[3]);
            return 1;
        }
        mdp::config cfg;
        cfg.listen = mdp::resolve(argv[1], argv[2]);
        cfg.block_size = mdp::block_size_medium;
        mdp::context ctx(cfg);
        ctx.start();
        auto receiver = ctx.open_receiver();
        if (!receiver) {
            return 1;
        }
        std::printf("file sink on %s\n", mdp::to_string(ctx.local_endpoint()).c_str());
        std::fflush(stdout);

        const uint64_t size = std::strtoull(argv[4], nullptr, 10);
        const uint64_t count = (size + message_bytes - 1) / message_bytes;
        std::vector<bool> seen(count, false);
        uint64_t received = 0;
        uint64_t wrong = 0;
        while (received < count) {
            const auto views = receiver->take(8, std::chrono::seconds(10));
            if (views.empty()) {
                break; // the source is gone
            }
            for (const mdp::received_view& view : views) {
                const uint64_t number = view.id - 1;
                const uint64_t offset = number * message_bytes;
                if (view.id == 0 || number >= count || seen[number] || view.size != std::min(message_bytes, size - offset)) {
                    wrong++;
                    continue;
                }
                // block_view has the layout of iovec: the views' blocks are written where they are
                const auto* iov = reinterpret_cast<const iovec*>(view.blocks.data());
                if (::pwritev(fd, iov, static_cast<int>(view.blocks.size()), static_cast<off_t>(offset)) !=
                    static_cast<ssize_t>(view.size)) {
                    std::perror("pwritev");
                    return 1;
                }
                seen[number] = true;
                received++;
            }
            receiver->release(views.size()); // the blocks are the library's again
        }
        std::printf("received %llu of %llu messages, %llu wrong or repeated\n",
                    static_cast<unsigned long long>(received),
                    static_cast<unsigned long long>(count),
                    static_cast<unsigned long long>(wrong));
        ctx.stop(std::chrono::seconds(5)); // the source learns the outcomes of the last messages
        return received == count && wrong == 0 ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "file_sink: %s\n", e.what());
        return 1;
    }
}
