// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "smp_execution_probe.h"

// BSP boot test, IF=0. Verifies both local idle timer modes on each AP.
[[nodiscard]] bool
kernel_ap_wait_probe(const SmpExecutionTarget* targets, size_t count, uint64_t period_ns);
