// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Once on the BSP with IF=0. Borrows a persistent UC page. Configures only
// the 64-bit main counter, with all comparators disabled. Owns the block.
[[nodiscard]] bool hal_hpet_initialize(uintptr_t mapping, uint32_t block_id, uint32_t* out_period);
// Stable, full-width snapshot. Output unchanged if the hardware cannot be read.
[[nodiscard]] bool hal_hpet_read(uint64_t* out_ticks);
