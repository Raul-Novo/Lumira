// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// Aligned normal WB memory only. External calls also constrain compiler
// reordering of the associated read-only mailbox inputs and written results.
[[nodiscard]] uint32_t x64_ap_load_state(const uint32_t* address);
void x64_ap_store_state(uint32_t* address, uint32_t state);
void x64_cpu_relax(void);
