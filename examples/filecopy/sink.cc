// The MDP use of the file sink: take() hands out the messages as lists of blocks of the library's memory, each is written to
// the file with one pwritev() of the blocks as they are, and release() gives them back. The placement of the datagrams into
// the blocks is the only copy of the library's on this side.
#include "filecopy.h"

#include "run.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <sys/uio.h>

#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <stdexcept>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace filecopy {

written sink(mdp::config cfg, const std::string& path, uint64_t bytes)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), path);
    }
    cfg.block_size = mdp::block_size_medium;
    mdp::context ctx(cfg);
    ctx.start();
    auto receiver = ctx.open_receiver();
    if (!receiver) {
        throw std::runtime_error("the context is stopping");
    }
    example::announce("file sink", ctx);

    const uint64_t count = (bytes + message_bytes - 1) / message_bytes;
    std::vector<bool> seen(count, false);
    written result;
    while (result.messages < count) {
        const auto views = receiver->take(8, std::chrono::seconds(10));
        if (views.empty()) {
            break; // the source is gone
        }
        for (const mdp::received_view& view : views) {
            const uint64_t number = view.id - 1; // the library numbers a peer's messages from 1
            const uint64_t offset = number * message_bytes;
            if (view.id == 0 || number >= count || seen[number] || view.size != std::min(message_bytes, bytes - offset)) {
                result.wrong++;
                continue;
            }
            // `blocks` are the message in index order, in the library's memory; block_view has the layout of iovec, so the
            // blocks are written where they are.
            const auto* iov = reinterpret_cast<const iovec*>(view.blocks.data());
            if (::pwritev(fd, iov, static_cast<int>(view.blocks.size()), static_cast<off_t>(offset)) !=
                static_cast<ssize_t>(view.size)) {
                throw std::system_error(errno, std::generic_category(), "pwritev " + path);
            }
            seen[number] = true;
            result.messages++;
        }
        receiver->release(views.size()); // the blocks are the library's again
    }
    ::close(fd);
    ctx.stop(std::chrono::seconds(5)); // the source learns the outcomes of the last messages
    return result;
}

} // namespace filecopy
