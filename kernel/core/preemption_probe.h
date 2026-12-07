// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/scheduler.h"

[[nodiscard]] bool kernel_preemption_probe(Scheduler* scheduler, uint64_t period_ns);
