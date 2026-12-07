// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*HalTimerCallback)(void* argument, bool from_user);

// BSP with IF=0. Binds the shared timer vector and masks the legacy PIC.
[[nodiscard]] bool hal_local_timer_bind(void);
// Once on each CPU with IF=0, after local xAPIC initialization and binding.
[[nodiscard]] bool hal_local_timer_initialize(void);

// Masked, divide-by-16 one-shot used for calibration. No IRQ is delivered.
[[nodiscard]] bool hal_local_timer_begin_measurement(void);
[[nodiscard]] bool hal_local_timer_remaining(uint32_t* out_remaining);

// Periodic mode with divide-by-16. Initial count is in divided bus ticks.
// Local CPU, IF=0. Caller controls IRQ delivery.
// Optional callback runs after EOI and may suspend its own IRQ continuation.
// Stop unbinds future deliveries. Keep the argument live for suspended calls.
[[nodiscard]] bool
hal_local_timer_start_periodic(uint32_t initial_count, HalTimerCallback callback, void* argument);
// Unmasked one-shot with the same count units and IF=0 contract.
[[nodiscard]] bool hal_local_timer_start_once(uint32_t initial_count);
void hal_local_timer_stop(void);  // IF=0. A queued IRQ may still be acknowledged.

// Number of handled IRQs on the local CPU while armed, modulo 2^64.
[[nodiscard]] uint64_t hal_local_timer_ticks(void);
