// The MDP use of the file source: claim_message() holds the blocks of a whole message, the file is read into them with one
// preadv(), and commit_message() sends them. The blocks are the message: nothing is copied by the library.
#include "filecopy.h"

#include "mdp/batch.h"
#include "mdp/context.h"

#include <sys/stat.h>
#include <sys/uio.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace filecopy {

sent source(mdp::config cfg, const mdp::endpoint& sink, const std::string& path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat st{};
    if (fd < 0 || ::fstat(fd, &st) != 0) {
        throw std::system_error(errno, std::generic_category(), path);
    }
    sent result;
    result.bytes = static_cast<uint64_t>(st.st_size);
    result.messages = (result.bytes + message_bytes - 1) / message_bytes;

    // Blocks of 4 KiB (config::block_size): a message of 1 MiB is 256 of them. The sink uses the same size.
    cfg.block_size = mdp::block_size_medium;
    mdp::context ctx(cfg);
    ctx.start();
    auto sender = ctx.open_sender(ctx.connect(sink));
    if (!sender) {
        throw std::runtime_error("the context is stopping");
    }

    uint64_t committed = 0;
    uint64_t ended = 0;
    std::array<mdp::completion, 32> ranges{};
    const auto read = [&](std::chrono::milliseconds timeout) {
        const size_t n = sender->completed(ranges, timeout);
        for (size_t i = 0; i < n; i++) {
            ended += ranges[i].count;
            result.delivered += ranges[i].outcome == mdp::event_type::delivered ? ranges[i].count : 0;
        }
    };

    std::vector<iovec> iov;
    while (committed < result.messages) {
        const uint64_t offset = committed * message_bytes;
        const uint64_t bytes = std::min(message_bytes, result.bytes - offset);
        // All the blocks of a message of `bytes`, or none: the claim holds them until it is committed or destroyed.
        mdp::claim_message_result claim = sender->claim_message(bytes);
        if (claim.status == mdp::send_status::queue_full) {
            read(std::chrono::milliseconds(100)); // room comes back with the outcomes read
            continue;
        }
        if (claim.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("claim_message: ") + mdp::to_string(claim.status));
        }
        iov.clear();
        for (const mdp::block_span& b : claim.claim.blocks()) {
            iov.push_back({ b.data, b.size });
        }
        // the blocks are the message: the file is read into them
        if (::preadv(fd, iov.data(), static_cast<int>(iov.size()), static_cast<off_t>(offset)) != static_cast<ssize_t>(bytes)) {
            throw std::system_error(errno, std::generic_category(), "preadv " + path);
        }
        const mdp::commit_result done = sender->commit_message(claim.claim);
        if (done.status != mdp::send_status::ok) {
            throw std::runtime_error(std::string("commit_message: ") + mdp::to_string(done.status));
        }
        committed++;
        read(std::chrono::milliseconds(0));
    }
    while (ended < result.messages) {
        read(std::chrono::milliseconds(100));
    }
    ::close(fd);
    ctx.stop(std::chrono::seconds(5)); // the sink's own stop() ends when it has seen the last watermark
    return result;
}

} // namespace filecopy
