// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "smp_execution_probe.h"

// BSP boot test with IF=0 and the BSP timer stopped. Tests every AP in pairs.
[[nodiscard]] bool
kernel_ap_preemption_probe(const SmpExecutionTarget* targets, size_t count, uint64_t period_ns);
