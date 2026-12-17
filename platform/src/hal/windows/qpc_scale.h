// SPDX-License-Identifier: MIT
// Overflow-safe performance-counter tick conversion (internal to the HAL)

#ifndef EAI_HAL_QPC_SCALE_H
#define EAI_HAL_QPC_SCALE_H

#include <stdint.h>

/* Convert a tick count at `freq` ticks per second to `scale` units per second
 * without overflowing: `count * scale` overflows int64 once the counter passes
 * INT64_MAX / scale (about 10.7 days of uptime at 10 MHz for microseconds).
 * Splitting into whole seconds and remainder keeps every product below
 * freq * scale, which fits for any realistic counter frequency.
 * Kept free of <windows.h> so the arithmetic is unit-testable on every host. */
static inline uint64_t eai_hal_qpc_scale(uint64_t count, uint64_t freq, uint64_t scale)
{
    return (count / freq) * scale + (count % freq) * scale / freq;
}

#endif /* EAI_HAL_QPC_SCALE_H */
