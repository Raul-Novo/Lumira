// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// Private Microsoft x64 ABI. Ring 0, IF=0. Zero means unsupported state.
unsigned int x64_paging_capabilities(void);
uint64_t x64_paging_pat(void);  // IA32_PAT, or zero if absent.
uint64_t x64_paging_root(void);
void x64_paging_switch(uint64_t root);
void x64_paging_invalidate(uint64_t address);
// Returns the original value of an aligned 64-bit PTE.
uint64_t x64_paging_compare_exchange(volatile uint64_t* slot, uint64_t expected, uint64_t desired);
// Discards the loader stack during the switch. Stack top and context must
// already be resident in the new root, and the entry code in both roots.
[[noreturn]] void x64_ap_activate(uint64_t root, uintptr_t stack_top, void* context);
