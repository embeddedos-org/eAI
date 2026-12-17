// SPDX-License-Identifier: MIT
// HAL Timer implementation for Windows

#include "eai/platform.h"

#ifdef _WIN32

#include <windows.h>

/* Convert a performance-counter reading to `scale` units per second without
 * overflowing: `count * scale` overflows int64 once the counter passes
 * INT64_MAX / scale (about 10.7 days of uptime at 10 MHz for microseconds).
 * Splitting into whole seconds and remainder keeps every product below
 * freq * scale, which fits for any realistic counter frequency. */
static uint64_t qpc_scale(LARGE_INTEGER count, LARGE_INTEGER freq, uint64_t scale)
{
    uint64_t c = (uint64_t)count.QuadPart;
    uint64_t f = (uint64_t)freq.QuadPart;
    return (c / f) * scale + (c % f) * scale / f;
}

static uint64_t win_get_time_ms(void)
{
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return qpc_scale(count, freq, 1000);
}

static uint64_t win_get_time_us(void)
{
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return qpc_scale(count, freq, 1000000);
}

static void win_sleep_ms(uint32_t ms)
{
    Sleep(ms);
}

static void win_sleep_us(uint32_t us)
{
    /* Windows doesn't have sub-ms sleep natively; use busy-wait for short durations */
    if (us >= 1000) {
        Sleep(us / 1000);
    } else {
        LARGE_INTEGER freq, start, now;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&start);
        uint64_t target = (uint64_t)us * freq.QuadPart / 1000000;
        do {
            QueryPerformanceCounter(&now);
        } while ((uint64_t)(now.QuadPart - start.QuadPart) < target);
    }
}

const eai_hal_timer_ops_t eai_hal_windows_timer_ops = {
    .get_time_ms = win_get_time_ms,
    .get_time_us = win_get_time_us,
    .sleep_ms    = win_sleep_ms,
    .sleep_us    = win_sleep_us,
};

#endif /* _WIN32 */
