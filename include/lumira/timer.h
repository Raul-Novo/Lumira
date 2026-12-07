// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*TimerTickHandler)(void* argument, bool from_user);

// Once per CPU, IF=0, with the calibrated local timer available.
[[nodiscard]] bool timer_initialize(uint32_t divided_hz);

// Local CPU, IF=0. Period in nanoseconds. A handler is optional and runs with IF=0
// after EOI. Its argument must live through any suspended handler invocation.
[[nodiscard]] bool
timer_start_periodic(uint64_t period_ns, TimerTickHandler handler, void* argument);
[[nodiscard]] bool timer_stop_periodic(void);

// Owning CPU, IF=0 on entry and return. Uses the next periodic tick when running, or
// borrows the idle timer for a one-shot. Returns immediately if already due.
// Success can mean an early wake. The caller rechecks the monotonic clock.
// False means the timing source, configuration or timer ownership failed.
[[nodiscard]] bool timer_idle_until(uint64_t deadline_ns);
