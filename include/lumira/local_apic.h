// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*HalIpiHandler)(uint32_t receiver);

typedef enum HalIpiKind {
  HAL_IPI_PROBE,
  HAL_IPI_TLB,
  HAL_IPI_WAKE,  // Interrupts an idle CPU so its owner can recheck published work.
} HalIpiKind;

typedef enum HalIpiStatus {
  HAL_IPI_OK,
  HAL_IPI_INVALID_TARGET,
  HAL_IPI_INVALID_KIND,
  HAL_IPI_UNAVAILABLE,
  HAL_IPI_BUSY,
} HalIpiStatus;

// Enabled xAPIC physical page on the calling CPU, or zero if unsupported.
[[nodiscard]] uint64_t hal_local_apic_physical(void);

// BSP, IF=0, before AP publication. Records a persistent strong-UC mapping
// without dereferencing it. Both callbacks run on the receiving CPU after EOI.
[[nodiscard]] bool hal_local_apic_prepare(uintptr_t mapping,
                                          uint64_t physical,
                                          HalIpiHandler probe,
                                          HalIpiHandler tlb);

// Once per CPU, IF=0 in the kernel root. Checks local MMIO identity and masks
// the LVT before enabling the local APIC in software.
[[nodiscard]] bool hal_local_apic_initialize(uint32_t expected_id);

// IF=0 on an initialized CPU. Queues a fixed, physical, unicast IPI. OK is
// ICR acceptance of the command. A receiver protocol confirms delivery.
// Waits a bounded number of polls before returning HAL_IPI_BUSY.
[[nodiscard]] HalIpiStatus hal_local_apic_send_ipi(uint32_t target, HalIpiKind kind);

// IF=0 in an interrupt on an initialized local APIC. Complete one delivery.
void hal_local_apic_eoi(void);

// On the receiving CPU with IF=0. Counts acknowledged wake interrupts,
// modulo 2^64. Output stays unchanged when the local APIC is unavailable.
[[nodiscard]] bool hal_local_apic_wake_count(uint64_t* out_count);
