// The file the blockfile server serves (boilerplate): a file of whole blocks, mapped shared, that the server reads and writes
// where it lies. Nothing here calls MDP.
#pragma once

#include "protocol.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace blockfile {

[[noreturn]] inline void fail(const std::string& what)
{
    throw std::system_error(errno, std::generic_category(), what);
}

// A file of whole blocks, mapped shared.
class mapped_file
{
public:
    mapped_file(const std::string& path, std::optional<size_t> create_size)
    {
        const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC | (create_size ? O_CREAT : 0), 0644);
        if (fd < 0) {
            fail("open " + path);
        }
        struct stat st = {};
        if (::fstat(fd, &st) != 0) {
            fail("stat " + path);
        }
        size_ = static_cast<size_t>(st.st_size);
        if (create_size && size_ == 0) {
            // reserve the space now: a full file system is an error here, not a SIGBUS at a later write
            const int error = ::posix_fallocate(fd, 0, static_cast<off_t>(*create_size));
            if (error != 0) {
                throw std::system_error(error, std::generic_category(), "allocate " + path);
            }
            size_ = *create_size;
        }
        if (create_size && size_ != *create_size) {
            throw std::runtime_error(path + " exists with another size; it is left as it is");
        }
        if (size_ == 0 || size_ % block_bytes != 0) {
            throw std::runtime_error(path + ": the size must be a positive multiple of 4096");
        }
        void* map = ::mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map == MAP_FAILED) {
            fail("mmap " + path);
        }
        data_ = static_cast<std::byte*>(map);
        ::close(fd);
    }
    mapped_file(const mapped_file&) = delete;
    mapped_file& operator=(const mapped_file&) = delete;
    ~mapped_file() { ::munmap(data_, size_); }

    uint64_t blocks() const { return size_ / block_bytes; }
    std::span<std::byte> block(uint64_t n) { return { data_ + n * block_bytes, block_bytes }; }

private:
    std::byte* data_ = nullptr;
    size_t size_ = 0;
};

} // namespace blockfile
