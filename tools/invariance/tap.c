/* LD_PRELOAD tap for the invariance harness (tools/invariance/run.py).
 *
 * Product code is not touched. The tap
 *  - for the original build only (which has the global): sets
 *    `number_of_load_messages` of the library to $MDP_TAP_LOAD_MESSAGES at
 *    load time (fixed message count). Current builds do not set the variable;
 *    tests/helper_peer takes the count from its own environment and sends it
 *    through the public API,
 *  - logs every datagram passed to sendmmsg (after the call, only those the
 *    kernel accepted) and returned by recvmmsg to $MDP_TAP_OUT, one line each:
 *      S|R <flags-hex> <id> <msg_size_bytes> <wire-bytes> <fnv1a64-of-payload>
 *    Both calls use two iovecs: the packed 20-byte header and the payload.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/uio.h>

static FILE* out;
static int applied;

__attribute__((constructor)) static void tap_init(void)
{
    const char* path = getenv("MDP_TAP_OUT");
    if (path) {
        out = fopen(path, "w");
    }
    const char* n = getenv("MDP_TAP_LOAD_MESSAGES");
    if (n) {
        int64_t* p = (int64_t*)dlsym(RTLD_DEFAULT, "number_of_load_messages");
        /* Not found in helper programs that load the tap (stdbuf). */
        if (p) {
            *p = strtoll(n, NULL, 10);
            applied = 1;
        }
    }
}

static uint64_t fnv(const unsigned char* p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    return h;
}

static void log_msgs(char dir, struct mmsghdr* msgs, int count, int use_len)
{
    if (!out) {
        return;
    }
    for (int i = 0; i < count; i++) {
        struct iovec* iov = msgs[i].msg_hdr.msg_iov;
        const unsigned char* h = (const unsigned char*)iov[0].iov_base;
        uint64_t fid;
        uint32_t size;
        memcpy(&fid, h, 8);
        memcpy(&size, h + 8, 4);
        size_t wire = use_len ? msgs[i].msg_len : iov[0].iov_len + iov[1].iov_len;
        size_t plen = wire > iov[0].iov_len ? wire - iov[0].iov_len : 0;
        if (plen > iov[1].iov_len) {
            plen = iov[1].iov_len;
        }
        fprintf(out,
                "%c %02x %" PRIu64 " %u %zu %016" PRIx64 "\n",
                dir,
                (unsigned)(fid >> 56),
                fid & ((1ull << 56) - 1),
                size,
                wire,
                fnv((const unsigned char*)iov[1].iov_base, plen));
    }
    fflush(out);
}

int sendmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags)
{
    static int (*real)(int, struct mmsghdr*, unsigned, int);
    if (!real) {
        real = dlsym(RTLD_NEXT, "sendmmsg");
    }
    /* sizes are known before the call; lengths of sent packets are the iovec sums */
    if (getenv("MDP_TAP_LOAD_MESSAGES") && !applied) {
        fprintf(stderr, "tap: number_of_load_messages not found\n");
        _exit(3);
    }
    int r = real(fd, msgs, vlen, flags);
    if (r > 0) {
        log_msgs('S', msgs, r, 1);
    }
    return r;
}

int recvmmsg(int fd, struct mmsghdr* msgs, unsigned vlen, int flags, struct timespec* to)
{
    static int (*real)(int, struct mmsghdr*, unsigned, int, struct timespec*);
    if (!real) {
        real = dlsym(RTLD_NEXT, "recvmmsg");
    }
    int r = real(fd, msgs, vlen, flags, to);
    if (r > 0) {
        log_msgs('R', msgs, r, 1);
    }
    return r;
}
