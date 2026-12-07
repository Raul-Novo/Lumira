// SPDX-License-Identifier: MIT
#include "smp_work.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/smp_state.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"

typedef enum WorkState {
  WORK_OFFLINE,
  WORK_IDLE,
  WORK_POSTED,
  WORK_DONE,
} WorkState;

typedef struct WorkSlot {
  uint32_t state;
  SmpWorkEntry volatile entry;
  void* volatile argument;
  uint64_t started_ns;  // BSP only, from posting through collection.
} WorkSlot;

static WorkSlot s_slots[UINT8_MAX];
static uint32_t s_bsp_id = UINT32_MAX;
static const uint64_t k_work_timeout_ns = UINT64_C(2000000000);

[[noreturn]] static void fail(const char* reason, size_t length, uint32_t target);

bool smp_work_bind(const BootCpuTopology* topology) {
  if (topology == NULL || topology->count == 0 || topology->count > BOOT_MAX_CPUS ||
      topology->bsp_index >= topology->count || s_bsp_id != UINT32_MAX || cpu_irq_enabled() ||
      topology->lapic_ids[topology->bsp_index] != cpu_xapic_id()) {
    return false;
  }
  s_bsp_id = topology->lapic_ids[topology->bsp_index];
  for (size_t i = 0; i < topology->count; ++i) {
    if (i != topology->bsp_index) {
      x64_ap_store_state(&s_slots[topology->lapic_ids[i]].state, WORK_IDLE);
    }
  }
  return true;
}

bool smp_work_submit(uint32_t target, SmpWorkEntry entry, void* argument) {
  if (target >= UINT8_MAX || entry == NULL || cpu_irq_enabled() || cpu_xapic_id() != s_bsp_id) {
    return false;
  }
  WorkSlot* slot = &s_slots[target];
  if (x64_ap_load_state(&slot->state) != WORK_IDLE) {
    return false;
  }
  static const char k_send[] = "SMP:WORK:FAIL:SEND=";
  static const char k_clock[] = "SMP:WORK:FAIL:CLOCK=";
  if (clock_now_ns(&slot->started_ns) != CLOCK_OK) {
    fail(k_clock, sizeof k_clock - 1, target);
  }
  slot->entry = entry;
  slot->argument = argument;
  x64_ap_store_state(&slot->state, WORK_POSTED);
  if (hal_local_apic_send_ipi(target, HAL_IPI_WAKE) != HAL_IPI_OK) {
    fail(k_send, sizeof k_send - 1, target);
  }
  return true;
}

bool smp_work_collect(uint32_t target) {
  static const char k_state[] = "SMP:WORK:FAIL:STATE=";
  if (target >= UINT8_MAX || cpu_irq_enabled() || cpu_xapic_id() != s_bsp_id) {
    fail(k_state, sizeof k_state - 1, target);
  }
  WorkSlot* slot = &s_slots[target];
  uint32_t state = x64_ap_load_state(&slot->state);
  if (state == WORK_POSTED) {
    static const char k_clock[] = "SMP:WORK:FAIL:CLOCK=";
    static const char k_timeout[] = "SMP:WORK:FAIL:TIMEOUT=";
    uint64_t now;
    if (clock_now_ns(&now) != CLOCK_OK) {
      fail(k_clock, sizeof k_clock - 1, target);
    }
    if (now - slot->started_ns < k_work_timeout_ns) {
      return false;
    }
    state = x64_ap_load_state(&slot->state);
    if (state != WORK_DONE) {
      fail(k_timeout, sizeof k_timeout - 1, target);
    }
  }
  if (state != WORK_DONE) {
    fail(k_state, sizeof k_state - 1, target);
  }
  // Acquire observed the AP on its idle stack. It no longer uses the payload.
  slot->entry = NULL;
  slot->argument = NULL;
  x64_ap_store_state(&slot->state, WORK_IDLE);
  return true;
}

void smp_work_run(uint32_t receiver) {
  if (receiver >= UINT8_MAX) {
    hal_halt();
  }
  WorkSlot* slot = &s_slots[receiver];
  if (x64_ap_load_state(&slot->state) != WORK_POSTED) {
    return;
  }
  SmpWorkEntry entry = slot->entry;
  if (entry == NULL) {
    hal_halt();
  }
  entry(slot->argument);
  if (cpu_irq_enabled()) {
    hal_halt();
  }
  x64_ap_store_state(&slot->state, WORK_DONE);
}

static void fail(const char* reason, size_t length, uint32_t target) {
  diag_value(reason, length, target);
  hal_halt();  // An AP may still own the argument or be using a managed stack.
}
