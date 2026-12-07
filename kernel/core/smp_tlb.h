// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/vmm.h"

// Once on the BSP with IF=0, after all APs and the system clock are ready.
// Copies the validated boot topology and binds the active shared root.
[[nodiscard]] bool smp_tlb_bind(Vmm* vmm, const BootCpuTopology* topology);

// AP interrupt callback, IF=0 and after EOI. No allocation or logging.
void smp_tlb_receive(uint32_t receiver);

// Boot diagnostics only, on the BSP with IF=0. address must be a resident,
// aligned WB word in the shared root throughout the exchange.
[[nodiscard]] bool smp_tlb_verify_read(uint64_t address, uint64_t expected);
[[nodiscard]] uint64_t smp_tlb_receipts(void);  // Invalidation acknowledgements.
