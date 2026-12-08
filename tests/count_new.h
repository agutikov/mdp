// A counting replacement of the global operator new and delete, for tests and the allocation collector.
//
// Include it in exactly one translation unit of an executable (or of a preloaded library): it defines the
// replacement functions. It counts the calls and the requested bytes of all threads, and the calls of the calling
// thread. It is never part of the library or of a release build.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

static std::atomic<uint64_t> g_allocations{ 0 };     // operator new calls, all threads
static std::atomic<uint64_t> g_allocated_bytes{ 0 }; // bytes requested by them
static std::atomic<uint64_t> g_deallocations{ 0 };   // operator delete calls
static thread_local uint64_t t_allocations = 0;      // operator new calls of the calling thread

inline void count_new(std::size_t n)
{
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    g_allocated_bytes.fetch_add(n, std::memory_order_relaxed);
    t_allocations++;
}

void* operator new(std::size_t n)
{
    count_new(n);
    if (void* p = std::malloc(n ? n : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n)
{
    return operator new(n);
}
void* operator new(std::size_t n, std::align_val_t al)
{
    count_new(n);
    void* p = nullptr;
    if (posix_memalign(&p, static_cast<size_t>(al), n ? n : 1) != 0) {
        throw std::bad_alloc();
    }
    return p;
}
void* operator new[](std::size_t n, std::align_val_t al)
{
    return operator new(n, al);
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept
{
    count_new(n);
    return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept
{
    return operator new(n, std::nothrow);
}

// Not inlined: a compiler that sees free() in the caller of a replaced operator new takes the pair for mismatched.
[[gnu::noinline]] static void count_delete(void* p) noexcept
{
    g_deallocations.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}

void operator delete(void* p) noexcept
{
    count_delete(p);
}
void operator delete[](void* p) noexcept
{
    count_delete(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    count_delete(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    count_delete(p);
}
void operator delete(void* p, std::align_val_t) noexcept
{
    count_delete(p);
}
void operator delete[](void* p, std::align_val_t) noexcept
{
    count_delete(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{
    count_delete(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{
    count_delete(p);
}
