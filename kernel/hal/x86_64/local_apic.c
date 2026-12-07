// SPDX-License-Identifier: MIT
#include "lumira/local_apic.h"

#include <stddef.h>
#include <stdint.h>

#include "../../arch/x86_64/smp_state.h"
#include "apic_registers.h"
#include "lumira/cpu.h"
#include "lumira/irq_state.h"
#include "lumira/pmm.h"

static const uint32_t k_software_enable = 0x100;
static const uint32_t k_icr_pending = 0x1000;
static const uint32_t k_icr_assert = 0x4000;
static const unsigned int k_id_shift = 24;
static const unsigned int k_icr_polls = 65536;

// Only the BSP publishes these values, before either AP code or IPIs can
// run. The same virtual address refers to each executing CPU's own registers.
static volatile uint32_t* s_registers;
static uint64_t s_physical;
static HalIpiHandler s_ipi_handler;
static HalIpiHandler s_tlb_handler;
// Each slot is written only by that CPU's wake interrupt and read with IF=0.
static volatile uint64_t s_wake_counts[UINT8_MAX];

static void ipi_interrupt(void);
static void tlb_interrupt(void);
static void wake_interrupt(void);
static void acknowledge(HalIpiHandler handler);
static void mask_local_sources(unsigned int max_lvt);
static uint32_t local_id(void);

bool hal_local_apic_prepare(uintptr_t mapping,
                            uint64_t physical,
                            HalIpiHandler probe,
                            HalIpiHandler tlb) {
  if (mapping == 0 || mapping % PMM_PAGE_SIZE != 0 || physical == 0 ||
      physical % PMM_PAGE_SIZE != 0 || probe == NULL || tlb == NULL || s_registers != NULL ||
      !cpu_bind_ipis(ipi_interrupt, tlb_interrupt, wake_interrupt)) {
    return false;
  }
  s_physical = physical;
  s_registers = (volatile uint32_t*)mapping;
  s_ipi_handler = probe;
  s_tlb_handler = tlb;
  return true;
}

bool hal_local_apic_initialize(uint32_t expected_id) {
  if (s_registers == NULL || cpu_irq_enabled() || hal_local_apic_physical() != s_physical ||
      local_id() != expected_id) {
    return false;
  }
  uint32_t version = x64_apic_read(APIC_VERSION);
  unsigned int max_lvt = (version >> 16U) & 0xffU;
  if ((version & 0xf0U) != 0x10U || max_lvt < 5 || max_lvt > 6) {
    return false;
  }
  mask_local_sources(max_lvt);
  x64_apic_write(APIC_INITIAL_COUNT, 0);
  x64_apic_write(APIC_TASK_PRIORITY, 0);
  uint32_t spurious = k_software_enable | (uint32_t)CPU_VECTOR_LOCAL_SPURIOUS;
  x64_apic_write(APIC_SPURIOUS, spurious);
  return (x64_apic_read(APIC_SPURIOUS) == spurious &&
          x64_apic_read(APIC_LVT_TIMER) == (k_apic_lvt_mask | (uint32_t)CPU_VECTOR_LOCAL_TIMER) &&
          x64_apic_read(APIC_TASK_PRIORITY) == 0) != 0;
}

HalIpiStatus hal_local_apic_send_ipi(uint32_t target, HalIpiKind kind) {
  uint32_t vector;
  switch (kind) {
    case HAL_IPI_PROBE:
      vector = CPU_VECTOR_IPI;
      break;
    case HAL_IPI_TLB:
      vector = CPU_VECTOR_TLB;
      break;
    case HAL_IPI_WAKE:
      vector = CPU_VECTOR_WAKE;
      break;
    default:
      return HAL_IPI_INVALID_KIND;
  }
  if (s_registers == NULL || cpu_irq_enabled() ||
      (x64_apic_read(APIC_SPURIOUS) & k_software_enable) == 0) {
    return HAL_IPI_UNAVAILABLE;
  }
  // Physical destination 0xff broadcasts. This interface supports unicast.
  if (target >= UINT8_MAX || target == local_id()) {
    return HAL_IPI_INVALID_TARGET;
  }
  unsigned int polls = 0;
  while ((x64_apic_read(APIC_ICR_LOW) & k_icr_pending) != 0) {
    if (++polls == k_icr_polls) {
      return HAL_IPI_BUSY;
    }
    x64_cpu_relax();
  }
  // The low write submits the command. IF=0 serializes the two writes on
  // this CPU; other CPUs access their own ICR through the same mapping.
  x64_apic_write(APIC_ICR_HIGH, target << k_id_shift);
  x64_apic_write(APIC_ICR_LOW, k_icr_assert | vector);
  return HAL_IPI_OK;
}

uint32_t x64_apic_read(unsigned int reg) {
  return s_registers[reg / sizeof *s_registers];
}

void x64_apic_write(unsigned int reg, uint32_t value) {
  s_registers[reg / sizeof *s_registers] = value;
}

static void ipi_interrupt(void) {
  acknowledge(s_ipi_handler);
}

static void tlb_interrupt(void) {
  acknowledge(s_tlb_handler);
}

void hal_local_apic_eoi(void) {
  x64_apic_write(APIC_EOI, 0);
}

bool hal_local_apic_wake_count(uint64_t* out_count) {
  if (s_registers == NULL || out_count == NULL || cpu_irq_enabled()) {
    return false;
  }
  uint32_t receiver = local_id();
  if (receiver >= UINT8_MAX) {
    return false;
  }
  *out_count = s_wake_counts[receiver];
  return true;
}

static void wake_interrupt(void) {
  uint32_t receiver = local_id();
  if (receiver < UINT8_MAX) {
    s_wake_counts[receiver] = s_wake_counts[receiver] + 1U;
  }
  // The receiving CPU rechecks its own work or ready queue after IRETQ.
  hal_local_apic_eoi();
}

static void acknowledge(HalIpiHandler handler) {
  uint32_t receiver = local_id();
  hal_local_apic_eoi();
  handler(receiver);
}

static void mask_local_sources(unsigned int max_lvt) {
  static const unsigned int k_offsets[] = {APIC_LVT_ERROR,
                                           APIC_LVT_LINT0,
                                           APIC_LVT_LINT1,
                                           APIC_LVT_PERF,
                                           APIC_LVT_THERMAL};
  x64_apic_write(APIC_LVT_TIMER, k_apic_lvt_mask | (uint32_t)CPU_VECTOR_LOCAL_TIMER);
  for (size_t i = 0; i < sizeof k_offsets / sizeof *k_offsets; ++i) {
    x64_apic_write(k_offsets[i], k_apic_lvt_mask | (uint32_t)CPU_VECTOR_LOCAL_SPURIOUS);
  }
  if (max_lvt == 6) {
    x64_apic_write(APIC_LVT_CMCI, k_apic_lvt_mask | (uint32_t)CPU_VECTOR_LOCAL_SPURIOUS);
  }
}

static uint32_t local_id(void) {
  return x64_apic_read(APIC_ID) >> k_id_shift;
}
