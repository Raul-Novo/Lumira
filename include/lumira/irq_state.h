// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t CpuIrqState;

// Ring 0 on the calling CPU. Save and disable maskable interrupts. Restore each returned
// token once, in LIFO order on its original execution context. NMI and SMP
// are outside this protection. These calls are compiler barriers to callers.
[[nodiscard]] CpuIrqState cpu_irq_save(void);
void cpu_irq_restore(CpuIrqState state);
[[nodiscard]] bool cpu_irq_enabled(void);

// Ring 0 on the calling CPU. Opens delivery once ready for interruption.
void cpu_irq_enable(void);

// IF=0, with an enabled interrupt source capable of waking this CPU.
// Atomically opens the delivery window and halts. Returns with IF=0.
void cpu_irq_idle_once(void);
