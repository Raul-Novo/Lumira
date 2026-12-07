// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#include "lumira/scheduler.h"

// QEMU diagnostics, called with IF=0 and the test timer stopped.
[[nodiscard]] unsigned int x64_context_probe(Scheduler* scheduler, uint64_t seed);
[[nodiscard]] unsigned int x64_irq_mask_probe(void);
