// Cost of datagram checksums over a header and a payload held in two separate
// buffers (two iovecs): the CRC-32 the library used before (bytewise table), the
// library's CRC-32C in software and with the processor's instruction, and
// xxHash when it is installed. Not part of the library or the gate; run it with
// tools/bench_checksum/run.sh, which prints the machine state beside the numbers.
//
// "Header" is the 16 header bytes the checksum covers (the 4-byte field itself
// is excluded). "TSC cycles" are reference-clock ticks, not core cycles: with
// frequency scaling they differ by the ratio of core to TSC frequency.
#include "wire.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sched.h>
#include <string>
#include <vector>
#include <x86intrin.h>

#ifdef HAVE_XXHASH
#include <xxhash.h>
#endif

using bytes = std::span<const std::byte>;
using clk = std::chrono::steady_clock;

// The checksum the library had before: CRC-32 (IEEE), one table lookup per byte.
static uint32_t crc32_bytewise(bytes a, bytes b)
{
    static const std::array<uint32_t, 256> t = [] {
        std::array<uint32_t, 256> x{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            x[i] = c;
        }
        return x;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (bytes s : { a, b }) {
        for (std::byte v : s) {
            crc = t[(crc ^ static_cast<uint8_t>(v)) & 0xFF] ^ (crc >> 8);
        }
    }
    return ~crc;
}

static std::string slurp(const std::string& path)
{
    std::ifstream f(path);
    std::string s;
    std::getline(f, s);
    return s;
}

static double tsc_ghz()
{
    auto t0 = clk::now();
    uint64_t c0 = __rdtsc();
    while (clk::now() - t0 < std::chrono::milliseconds(200)) {
    }
    uint64_t c1 = __rdtsc();
    auto t1 = clk::now();
    return static_cast<double>(c1 - c0) / std::chrono::duration<double, std::nano>(t1 - t0).count();
}

struct algo
{
    std::string name;
    std::function<uint64_t(bytes, bytes)> run;
};

int main(int argc, char** argv)
{
    int cpu = argc > 1 ? std::atoi(argv[1]) : 2;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set) != 0) {
        std::perror("sched_setaffinity");
        return 1;
    }
    std::string dir = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpufreq/";
    std::string freq_before = slurp(dir + "scaling_cur_freq");
    std::printf("cpu model: ");
    {
        std::ifstream f("/proc/cpuinfo");
        std::string line;
        while (std::getline(f, line)) {
            if (line.rfind("model name", 0) == 0) {
                std::printf("%s\n", line.substr(line.find(':') + 2).c_str());
                break;
            }
        }
    }
    std::printf("pinned to cpu %d (sched_getcpu now %d)\n", cpu, sched_getcpu());
    std::printf("governor: %s  driver: %s  epp: %s\n", slurp(dir + "scaling_governor").c_str(), slurp(dir + "scaling_driver").c_str(),
                slurp(dir + "energy_performance_preference").c_str());
    std::printf("scaling_min/max_freq kHz: %s / %s  (cur before: %s)\n", slurp(dir + "scaling_min_freq").c_str(),
                slurp(dir + "scaling_max_freq").c_str(), freq_before.c_str());
    std::printf("no_turbo: %s\n", slurp("/sys/devices/system/cpu/intel_pstate/no_turbo").c_str());
    std::printf("load average: %s\n", slurp("/proc/loadavg").c_str());
    std::printf("crc32c hardware in use: %s\n", mdp::wire::crc32c_hardware() ? "yes" : "no");
    // spin first: under a scaling governor the core starts the run at its lowest frequency
    {
        auto t0 = clk::now();
        volatile uint64_t spin = 0;
        while (clk::now() - t0 < std::chrono::seconds(1)) {
            spin = spin + 1;
        }
        std::printf("cur freq kHz after a 1 s warm-up spin: %s\n", slurp(dir + "scaling_cur_freq").c_str());
    }
    double ghz = tsc_ghz();
    std::printf("TSC: %.3f GHz\n", ghz);
#ifdef HAVE_XXHASH
    std::printf("xxHash: %s (XXH_VERSION_NUMBER %d)\n", "found", XXH_VERSION_NUMBER);
#else
    std::printf("xxHash: not found on this host, skipped\n");
#endif

    std::vector<algo> algos;
    algos.push_back({ "crc32-ieee-bytewise (before)", [](bytes a, bytes b) { return uint64_t{ crc32_bytewise(a, b) }; } });
    algos.push_back({ "crc32c-software", [](bytes a, bytes b) { return uint64_t{ mdp::wire::crc32c_software(a, b) }; } });
    algos.push_back({ "crc32c (library)", [](bytes a, bytes b) { return uint64_t{ mdp::wire::crc32c(a, b) }; } });
#ifdef HAVE_XXHASH
    algos.push_back({ "xxh3-64 (streaming, 2 buffers)", [](bytes a, bytes b) {
                         static XXH3_state_t* st = XXH3_createState();
                         XXH3_64bits_reset(st);
                         XXH3_64bits_update(st, a.data(), a.size());
                         XXH3_64bits_update(st, b.data(), b.size());
                         return uint64_t{ XXH3_64bits_digest(st) };
                     } });
    algos.push_back({ "xxh3-64 (payload only, one call)", [](bytes, bytes b) { return uint64_t{ XXH3_64bits(b.data(), b.size()) }; } });
    algos.push_back({ "xxh64 (streaming, 2 buffers)", [](bytes a, bytes b) {
                         static XXH64_state_t* st = XXH64_createState();
                         XXH64_reset(st, 0);
                         XXH64_update(st, a.data(), a.size());
                         XXH64_update(st, b.data(), b.size());
                         return uint64_t{ XXH64_digest(st) };
                     } });
#endif
    algos.push_back({ "memcpy of header+payload (reference)", nullptr });

    // 64 distinct packets per size, so the working set is a few hundred KiB
    // (L2), not one hot buffer.
    constexpr size_t header_bytes = 16, packets = 64;
    std::printf("\n%-40s %8s %9s %10s %12s\n", "algorithm", "payload", "GB/s", "ns/packet", "TSC cyc/pkt");
    for (size_t payload : { size_t{ 0 }, size_t{ 1024 }, size_t{ 4096 }, size_t{ 8192 } }) {
        std::vector<std::byte> hdr(packets * header_bytes), pay(packets * std::max<size_t>(payload, 1)), dst(header_bytes + payload + 1);
        uint32_t x = 99;
        for (auto& v : hdr) {
            x = x * 1664525u + 1013904223u;
            v = static_cast<std::byte>(x >> 24);
        }
        for (auto& v : pay) {
            x = x * 1664525u + 1013904223u;
            v = static_cast<std::byte>(x >> 24);
        }
        // all implementations must agree before they are timed
        uint32_t ref = mdp::wire::crc32c_software(bytes(hdr).first(header_bytes), bytes(pay).first(payload));
        if (mdp::wire::crc32c(bytes(hdr).first(header_bytes), bytes(pay).first(payload)) != ref) {
            std::printf("crc32c hardware and software disagree\n");
            return 1;
        }
        for (auto& a : algos) {
            // iterations so that a round lasts about 100 ms
            size_t iters = std::max<size_t>(2000, static_cast<size_t>(2e9 / (header_bytes + payload + 64)) / 20);
            volatile uint64_t sink = 0;
            double best_ns = 1e30;
            double best_cyc = 1e30;
            for (int round = 0; round < 7; round++) {
                uint64_t acc = 0;
                auto t0 = clk::now();
                uint64_t c0 = __rdtsc();
                for (size_t i = 0; i < iters; i++) {
                    size_t k = i % packets;
                    bytes h(hdr.data() + k * header_bytes, header_bytes);
                    bytes p(pay.data() + k * std::max<size_t>(payload, 1), payload);
                    if (a.run) {
                        acc += a.run(h, p);
                    } else {
                        std::memcpy(dst.data(), h.data(), h.size());
                        std::memcpy(dst.data() + h.size(), p.data(), p.size());
                        acc += static_cast<uint8_t>(dst[k % dst.size()]);
                    }
                }
                uint64_t c1 = __rdtsc();
                auto t1 = clk::now();
                sink = sink + acc;
                best_ns = std::min(best_ns, std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(iters));
                best_cyc = std::min(best_cyc, static_cast<double>(c1 - c0) / static_cast<double>(iters));
            }
            std::printf("%-40s %8zu %9.2f %10.1f %12.0f\n", a.name.c_str(), payload,
                        static_cast<double>(header_bytes + payload) / best_ns, best_ns, best_cyc);
        }
        std::printf("\n");
    }
    std::printf("cur freq kHz after: %s\n", slurp(dir + "scaling_cur_freq").c_str());
    std::printf("best of 7 rounds per cell; GB/s counts the 16 header bytes plus the payload\n");
    return 0;
}
