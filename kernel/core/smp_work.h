// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/boot.h"

typedef void (*SmpWorkEntry)(void* argument);

// BSP, IF=0, after rendezvous. topology is the validated online CPU set.
[[nodiscard]] bool smp_work_bind(const BootCpuTopology* topology);
// BSP, IF=0. Posts one request to the target's idle stack and returns.
// The callback enters and leaves with IF=0. It allows IRQs during sustained
// work. Entry and argument stay live through successful collection.
// False means this call did not publish a request. Failure after publication
// is fatal because the receiver may have started executing.
[[nodiscard]] bool smp_work_submit(uint32_t target, SmpWorkEntry entry, void* argument);
// BSP, IF=0. Requires a submitted, uncollected request for the target.
// True acquires completion and releases the slot. False means still pending.
// Lost completion, an invalid slot or a clock failure is fatal.
[[nodiscard]] bool smp_work_collect(uint32_t target);
// AP, IF=0, on its idle stack outside any interrupt handler.
void smp_work_run(uint32_t receiver);
