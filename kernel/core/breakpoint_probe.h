// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>

// Smoke harness. Bind on the BSP before starting any AP. Run on a scheduler
// worker's stack on the BSP or an AP. The probe preserves the caller's IF.
[[nodiscard]] bool kernel_breakpoint_probe_bind(void);
[[nodiscard]] bool kernel_breakpoint_probe_run(void);
