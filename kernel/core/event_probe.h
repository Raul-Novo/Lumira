// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "lumira/scheduler.h"
#include "smp_execution_probe.h"

// BSP boot test, IF=0. Exercises shared events, timer IRQs and real wake IPIs.
[[nodiscard]] bool
kernel_event_probe(Scheduler* primary, const SmpExecutionTarget* targets, size_t count);
