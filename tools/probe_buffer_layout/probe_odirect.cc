// Evidence for the buffer-layout note: which iovec layouts pwritev(O_DIRECT)
// accepts on the device under a directory, and how many device requests one
// write becomes. Not part of the library or the gate.
//
// usage: probe_odirect DIR [iterations]
//   DIR is on the device to probe (the file DIR/probe_odirect.bin, 16 MiB, is
//   created, written and removed). The block device is found through the
//   file's st_dev; its queue limits are read from sysfs.
//
// For each layout: whether the kernel accepts it (errno otherwise), mean time
// per pwritev, and device write requests per pwritev (delta of field 5 of
// /sys/dev/block/MAJ:MIN/stat over the run divided by the writes: the device
// is shared with the rest of the system, so a small excess is background I/O).

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string read_text(const std::string& path)
{
    std::ifstream f(path);
    std::string s;
    std::getline(f, s);
    return s.empty() ? "?" : s;
}

// Write requests completed by the device (field 5 of the stat file).
uint64_t device_writes(const std::string& stat_path)
{
    std::ifstream f(stat_path);
    uint64_t v[11] = {};
    for (auto& x : v) {
        f >> x;
    }
    return v[4];
}

struct layout
{
    const char* name;
    size_t total;       // bytes per pwritev
    size_t piece;       // bytes per iovec
    size_t mem_offset;  // offset of the first byte of each piece inside its own buffer slot
    size_t slot_stride; // distance between the slots of consecutive pieces
};

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s DIR [iterations]\n", argv[0]);
        return 2;
    }
    const std::string path = std::string(argv[1]) + "/probe_odirect.bin";
    const int iterations = argc > 2 ? atoi(argv[2]) : 2000;
    const size_t file_size = 16u << 20;

    // Prepare the file with ordinary writes, so that O_DIRECT overwrites allocated blocks.
    {
        int fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
        if (fd < 0) {
            perror("open");
            return 1;
        }
        std::vector<char> z(1 << 20, 0x5a);
        for (size_t off = 0; off < file_size; off += z.size()) {
            if (write(fd, z.data(), z.size()) != static_cast<ssize_t>(z.size())) {
                perror("write");
                return 1;
            }
        }
        fsync(fd);
        close(fd);
    }
    struct stat st;
    stat(path.c_str(), &st);
    char devdir[128];
    snprintf(devdir, sizeof(devdir), "/sys/dev/block/%u:%u", major(st.st_dev), minor(st.st_dev));
    // A partition's queue limits live on the whole disk: .../nvme0n1/nvme0n1p4 -> ../queue.
    std::string q = std::string(devdir) + "/queue";
    if (read_text(q + "/logical_block_size") == "?") {
        q = std::string(devdir) + "/../queue";
    }
    const std::string stat_path = std::string(devdir) + "/stat";
    printf("device %s (%s)\n", devdir, read_text(std::string(devdir) + "/uevent").c_str());
    printf("  logical_block_size %s  physical_block_size %s  dma_alignment %s  virt_boundary_mask %s  max_segments %s  "
           "max_sectors_kb %s\n",
           read_text(q + "/logical_block_size").c_str(),
           read_text(q + "/physical_block_size").c_str(),
           read_text(q + "/dma_alignment").c_str(),
           read_text(q + "/virt_boundary_mask").c_str(),
           read_text(q + "/max_segments").c_str(),
           read_text(q + "/max_sectors_kb").c_str());
#ifdef STATX_DIOALIGN
    {
        struct statx sx;
        if (statx(AT_FDCWD, path.c_str(), 0, STATX_DIOALIGN, &sx) == 0 && (sx.stx_mask & STATX_DIOALIGN)) {
            printf("  statx DIOALIGN of the file: memory %u, offset %u\n", sx.stx_dio_mem_align, sx.stx_dio_offset_align);
        } else {
            printf("  statx DIOALIGN of the file: not reported\n");
        }
    }
#endif

    int fd = open(path.c_str(), O_WRONLY | O_DIRECT);
    if (fd < 0) {
        perror("open O_DIRECT");
        return 1;
    }
    // One arena, 2 MiB, page aligned; pieces are placed at chosen offsets inside it.
    const size_t arena_size = 2u << 20;
    void* arena = nullptr;
    if (posix_memalign(&arena, 4096, arena_size) != 0) {
        return 1;
    }
    memset(arena, 0xa5, arena_size);
    auto* base = static_cast<char*>(arena);

    const layout layouts[] = {
        { "4K in 1 iovec, 4K-aligned", 4096, 4096, 0, 4096 },
        { "4K in 4 iovecs of 1K, contiguous in one page", 4096, 1024, 0, 1024 },
        { "4K in 4 iovecs of 1K, 1K-aligned, one per page", 4096, 1024, 1024, 4096 },
        { "4K in 4 iovecs of 1K, 1K-aligned, 2K slots (2 per page)", 4096, 1024, 1024, 2048 },
        { "4K in 4 iovecs of 1K at offset 20 of 2K slots (datagram slot, header first)", 4096, 1024, 20, 2048 },
        { "4K in 4 iovecs of 1K at offset 24 of 2K slots", 4096, 1024, 24, 2048 },
        { "4K in 8 iovecs of 512, 512-aligned, 1K slots", 4096, 512, 512, 1024 },
        { "4K in 1 iovec at offset 20 (one-iovec datagram slot)", 4096, 4096, 20, 8192 },
        { "1K in 1 iovec, 1K-aligned (one block per write)", 1024, 1024, 1024, 4096 },
        { "8K in 2 iovecs of 4K, 4K-aligned, 8K slots", 8192, 4096, 0, 8192 },
        { "8K in 8 iovecs of 1K, 1K-aligned, 2K slots", 8192, 1024, 1024, 2048 },
    };
    printf("\n%-78s %8s %12s %14s\n", "layout", "accepted", "us/write", "requests/write");
    for (const auto& l : layouts) {
        std::vector<iovec> iov;
        for (size_t i = 0; i < l.total / l.piece; i++) {
            iov.push_back({ base + i * l.slot_stride + l.mem_offset, l.piece });
        }
        // first try one write to see whether the layout is accepted
        ssize_t r = pwritev(fd, iov.data(), static_cast<int>(iov.size()), 0);
        if (r < 0) {
            printf("%-78s %8s %12s %14s\n", l.name, strerror(errno), "-", "-");
            continue;
        }
        uint64_t w0 = device_writes(stat_path);
        auto t0 = std::chrono::steady_clock::now();
        off_t off = 0;
        for (int k = 0; k < iterations; k++) {
            if (pwritev(fd, iov.data(), static_cast<int>(iov.size()), off) != static_cast<ssize_t>(l.total)) {
                perror("pwritev");
                return 1;
            }
            off = static_cast<off_t>((off + static_cast<off_t>(l.total)) % static_cast<off_t>(file_size));
        }
        auto t1 = std::chrono::steady_clock::now();
        uint64_t w1 = device_writes(stat_path);
        double us = std::chrono::duration<double, std::micro>(t1 - t0).count() / iterations;
        printf("%-78s %8s %12.1f %14.2f\n", l.name, "yes", us, static_cast<double>(w1 - w0) / iterations);
    }
    close(fd);
    unlink(path.c_str());
    free(arena);
    return 0;
}
