#include "clock.hpp"
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

namespace ron {

#if defined(_WIN32)
static u64 g_perf_frequency = 0;

void clock_init() noexcept {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    g_perf_frequency = static_cast<u64>(freq.QuadPart);
}

u64 clock_now_ns() noexcept {
    if (g_perf_frequency == 0) {
        clock_init();
    }
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    const u64 count = static_cast<u64>(counter.QuadPart);
    const u128 total_ns = static_cast<u128>(count) * 1'000'000'000ULL;
    return static_cast<u64>(total_ns / g_perf_frequency);
}
#else
void clock_init() noexcept {}

u64 clock_now_ns() noexcept {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<u64>(ts.tv_sec) * 1'000'000'000ULL + static_cast<u64>(ts.tv_nsec);
}
#endif

} // namespace ron
