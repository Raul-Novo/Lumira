// SPDX-License-Identifier: MIT
#include "smp_startup.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/paging.h"
#include "../arch/x86_64/smp_state.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "smp_tlb.h"
#include "smp_work.h"

enum {
  AP_STACK_BYTES = 65536,
  AP_IST_BYTES = 16384,
  AP_IPI_ROUNDS = 2,
};

typedef enum ApRegionIndex {
  AP_KERNEL_STACK,
  AP_DOUBLE_FAULT_STACK,
  AP_NMI_STACK,
  AP_MACHINE_CHECK_STACK,
  AP_CPU_TABLES,
  AP_REGION_COUNT,
} ApRegionIndex;

typedef enum ApState {
  AP_STARTING,
  AP_ONLINE,
  AP_WRONG_ID,
  AP_UNSUPPORTED_CPU,
  AP_BAD_STACK_OR_ROOT,
  AP_TABLES_FAILED,
  AP_TIMED_OUT,
  AP_CLOCK_FAILED,
  AP_LOCAL_APIC_FAILED,
  AP_BAD_IRQ_RETURN,
  AP_IPI_SEND_FAILED,
} ApState;

typedef struct ApMailbox {
  VmRegion regions[AP_REGION_COUNT];
  uint64_t root;
  uint64_t pat;
  unsigned int paging_bits;
  uint32_t lapic_id;
  uint32_t state;
  uint32_t ipi_received;
  uint32_t ipi_returned;
  volatile uintptr_t observed_stack;  // Compiler-visible across CPUs, published via state.
} ApMailbox;

static const uint64_t k_rendezvous_ns = UINT64_C(3000000000);
static const uint64_t k_ipi_timeout_ns = UINT64_C(1000000000);
static ApMailbox s_mailboxes[BOOT_MAX_CPUS];
static ApMailbox* s_targets[UINT8_MAX];
static BootCpuTopology s_topology;
static uint32_t s_bsp_id;
static bool s_ready;

static bool prepare_ap(ApMailbox* ap, VmArena* arena, const Vmm* vmm);
static bool guarded_region(const Vmm* vmm, VmRegion region);
static void reclaim_unpublished(VmArena* arena, size_t count);
static uint32_t wait_for_ap(const ApMailbox* ap, uint64_t started);
static uintptr_t region_top(VmRegion region);
static void receive_ipi(uint32_t receiver);
static bool verify_ipis(void);
static bool exchange_ipi(const ApMailbox* ap, uint32_t round, uint32_t replies);
[[noreturn]] static void ap_serve_ipis(ApMailbox* ap);
[[noreturn]] static void park_ap(ApMailbox* ap, ApState state);

bool kernel_smp_launch(VmArena* arena,
                       const Vmm* vmm,
                       uintptr_t apic_mapping,
                       uint64_t apic_physical) {
  if (arena == NULL || vmm == NULL || s_topology.count != 0 || cpu_irq_enabled()) {
    return false;
  }
  BootCpuTopology topology;
  BootStatus status = boot_copy_cpu_topology(&topology);
  if (status != BOOT_OK) {
    static const char k_topology_error[] = "SMP:TOPOLOGY:FAIL=";
    diag_value(k_topology_error, sizeof k_topology_error - 1, (uint64_t)status);
    return false;
  }
  VmmStats stats;
  unsigned int bits = x64_paging_capabilities();
  uint64_t pat = x64_paging_pat();
  if (cpu_xapic_id() != topology.lapic_ids[topology.bsp_index] || bits == 0 ||
      vmm_get_stats(vmm, &stats) != VMM_OK || stats.active || stats.root_physical == 0) {
    return false;
  }
  uintptr_t arguments[BOOT_MAX_CPUS] = {0};
  for (size_t i = 0; i < topology.count; ++i) {
    if (i == topology.bsp_index) {
      continue;
    }
    ApMailbox* ap = &s_mailboxes[i];
    ap->root = stats.root_physical;
    ap->paging_bits = bits;
    ap->pat = pat;
    ap->lapic_id = topology.lapic_ids[i];
    if (!prepare_ap(ap, arena, vmm)) {
      reclaim_unpublished(arena, topology.count);
      return false;
    }
    arguments[i] = (uintptr_t)ap;
  }
  if (!hal_local_apic_prepare(apic_mapping, apic_physical, receive_ipi, smp_tlb_receive)) {
    reclaim_unpublished(arena, topology.count);
    return false;
  }
  s_bsp_id = topology.lapic_ids[topology.bsp_index];
  for (size_t i = 0; i < topology.count; ++i) {
    s_targets[topology.lapic_ids[i]] = &s_mailboxes[i];
  }
  status = boot_release_aps(arguments, topology.count);
  if (status != BOOT_OK) {
    reclaim_unpublished(arena, topology.count);
    static const char k_release_error[] = "SMP:RELEASE:FAIL=";
    diag_value(k_release_error, sizeof k_release_error - 1, (uint64_t)status);
    return false;
  }
  s_topology = topology;
  return true;
}

bool kernel_smp_wait(Vmm* vmm) {
  uint64_t started;
  if (s_topology.count == 0 || cpu_irq_enabled() || clock_now_ns(&started) != CLOCK_OK) {
    return false;
  }
  static const char k_cpu_count[] = "SMP:CPUS=";
  static const char k_ap_count[] = "SMP:APS=";
  static const char k_bsp[] = "SMP:BSP:ID=";
  static const char k_id[] = "SMP:AP:ID=";
  static const char k_stack[] = "SMP:AP:STACK=";
  static const char k_tables[] = "SMP:AP:TABLES=";
  static const char k_failure[] = "SMP:AP:FAIL=";
  static const char k_ready[] = "SMP:READY\r\n";
  diag_value(k_cpu_count, sizeof k_cpu_count - 1, s_topology.count);
  diag_value(k_bsp, sizeof k_bsp - 1, s_topology.lapic_ids[s_topology.bsp_index]);
  for (size_t i = 0; i < s_topology.count; ++i) {
    if (i == s_topology.bsp_index) {
      continue;
    }
    const ApMailbox* ap = &s_mailboxes[i];
    uint32_t state = wait_for_ap(ap, started);
    diag_value(k_id, sizeof k_id - 1, ap->lapic_id);
    if (state != AP_ONLINE) {
      diag_value(k_failure, sizeof k_failure - 1, state);
      return false;
    }
    diag_value(k_stack, sizeof k_stack - 1, ap->observed_stack);
    diag_value(k_tables, sizeof k_tables - 1, ap->regions[AP_CPU_TABLES].address);
  }
  if (!verify_ipis() || !smp_tlb_bind(vmm, &s_topology) || !smp_work_bind(&s_topology)) {
    return false;
  }
  s_ready = true;
  diag_value(k_ap_count, sizeof k_ap_count - 1, s_topology.count - 1);
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

bool kernel_smp_copy_topology(BootCpuTopology* out_topology) {
  if (!s_ready || out_topology == NULL) {
    return false;
  }
  *out_topology = s_topology;
  return true;
}

void smp_secondary_bootstrap(void* context) {
  ApMailbox* ap = context;
  if (cpu_xapic_id() != ap->lapic_id) {
    park_ap(ap, AP_WRONG_ID);
  }
  if (x64_paging_capabilities() != ap->paging_bits || x64_paging_pat() != ap->pat) {
    park_ap(ap, AP_UNSUPPORTED_CPU);
  }
  x64_ap_activate(ap->root, region_top(ap->regions[AP_KERNEL_STACK]), ap);
}

void smp_secondary_online(void* context) {
  ApMailbox* ap = context;
  uintptr_t stack_probe = (uintptr_t)&ap;
  const VmRegion* regions = ap->regions;
  if (x64_paging_root() != ap->root || stack_probe < regions[AP_KERNEL_STACK].address ||
      stack_probe >= region_top(regions[AP_KERNEL_STACK])) {
    park_ap(ap, AP_BAD_STACK_OR_ROOT);
  }
  CpuStacks stacks = {region_top(regions[AP_KERNEL_STACK]),
                      region_top(regions[AP_DOUBLE_FAULT_STACK]),
                      region_top(regions[AP_NMI_STACK]),
                      region_top(regions[AP_MACHINE_CHECK_STACK])};
  if (!cpu_initialize_secondary((void*)(uintptr_t)regions[AP_CPU_TABLES].address,
                                regions[AP_CPU_TABLES].size,
                                &stacks)) {
    park_ap(ap, AP_TABLES_FAILED);
  }
  if (!hal_local_apic_initialize(ap->lapic_id)) {
    park_ap(ap, AP_LOCAL_APIC_FAILED);
  }
  ap->observed_stack = stack_probe;
  x64_ap_store_state(&ap->state, AP_ONLINE);
  ap_serve_ipis(ap);
}

static bool prepare_ap(ApMailbox* ap, VmArena* arena, const Vmm* vmm) {
  const size_t sizes[AP_REGION_COUNT] = {AP_STACK_BYTES,
                                         AP_IST_BYTES,
                                         AP_IST_BYTES,
                                         AP_IST_BYTES,
                                         cpu_secondary_storage_size()};
  for (size_t i = 0; i < AP_REGION_COUNT; ++i) {
    if (vm_arena_allocate(arena, sizes[i], &ap->regions[i]) != VM_ARENA_OK ||
        !guarded_region(vmm, ap->regions[i])) {
      return false;
    }
  }
  return true;
}

static bool guarded_region(const Vmm* vmm, VmRegion region) {
  VmmMapping mapping;
  return (vmm_query(vmm, region.address - 1, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(vmm, region_top(region), &mapping) == VMM_NOT_MAPPED &&
          vmm_query(vmm, region.address, &mapping) == VMM_OK && mapping.access == VMM_READ_WRITE &&
          mapping.type == VMM_WRITE_BACK &&
          vmm_query(vmm, region_top(region) - 1, &mapping) == VMM_OK &&
          mapping.access == VMM_READ_WRITE && mapping.type == VMM_WRITE_BACK) != 0;
}

static void reclaim_unpublished(VmArena* arena, size_t count) {
  for (size_t cpu = 0; cpu < count; ++cpu) {
    ApMailbox* ap = &s_mailboxes[cpu];
    for (size_t i = 0; i < AP_REGION_COUNT; ++i) {
      if (ap->regions[i].generation != 0 && vm_arena_free(arena, ap->regions[i]) != VM_ARENA_OK) {
        hal_halt();
      }
      ap->regions[i] = (VmRegion){0};
    }
  }
}

static uint32_t wait_for_ap(const ApMailbox* ap, uint64_t started) {
  uint32_t state;
  while ((state = x64_ap_load_state(&ap->state)) == AP_STARTING) {
    uint64_t now;
    if (clock_now_ns(&now) != CLOCK_OK) {
      return AP_CLOCK_FAILED;
    }
    if (now - started >= k_rendezvous_ns) {
      return AP_TIMED_OUT;
    }
    x64_cpu_relax();
  }
  return state;
}

static uintptr_t region_top(VmRegion region) {
  return (uintptr_t)(region.address + region.size);
}

static void receive_ipi(uint32_t receiver) {
  if (receiver >= UINT8_MAX || s_targets[receiver] == NULL) {
    hal_halt();
  }
  // Only the receiving CPU updates this slot. Locked publication pairs with
  // the other CPU's acquire load. The HAL has already written local EOI.
  uint32_t* received = &s_targets[receiver]->ipi_received;
  x64_ap_store_state(received, x64_ap_load_state(received) + 1);
}

static bool verify_ipis(void) {
  static const char k_failure[] = "SMP:IPI:FAIL=";
  static const char k_returns[] = "SMP:AP:IPI:RETURNS=";
  static const char k_replies[] = "SMP:IPI:REPLIES=";
  static const char k_ready[] = "SMP:IPI:OK\r\n";
  uint32_t replies = 0;
  if (hal_local_apic_send_ipi(s_bsp_id, HAL_IPI_PROBE) != HAL_IPI_INVALID_TARGET ||
      hal_local_apic_send_ipi(UINT8_MAX, HAL_IPI_PROBE) != HAL_IPI_INVALID_TARGET) {
    diag_value(k_failure, sizeof k_failure - 1, s_bsp_id);
    return false;
  }
  for (size_t i = 0; i < s_topology.count; ++i) {
    if (i == s_topology.bsp_index) {
      continue;
    }
    const ApMailbox* ap = &s_mailboxes[i];
    for (uint32_t round = 1; round <= AP_IPI_ROUNDS; ++round) {
      if (!exchange_ipi(ap, round, ++replies)) {
        diag_value(k_replies,
                   sizeof k_replies - 1,
                   x64_ap_load_state(&s_targets[s_bsp_id]->ipi_received));
        diag_value(k_failure, sizeof k_failure - 1, ap->lapic_id);
        return false;
      }
    }
  }
  // A stray delivery must not be mistaken for a response from the target.
  for (size_t i = 0; i < s_topology.count; ++i) {
    if (i == s_topology.bsp_index) {
      continue;
    }
    const ApMailbox* ap = &s_mailboxes[i];
    uint32_t returned = x64_ap_load_state(&ap->ipi_returned);
    if (returned != AP_IPI_ROUNDS || x64_ap_load_state(&ap->ipi_received) != returned) {
      diag_value(k_failure, sizeof k_failure - 1, ap->lapic_id);
      return false;
    }
    diag_value(k_returns, sizeof k_returns - 1, returned);
  }
  if (x64_ap_load_state(&s_targets[s_bsp_id]->ipi_received) != replies) {
    diag_value(k_failure, sizeof k_failure - 1, s_bsp_id);
    return false;
  }
  diag_value(k_replies, sizeof k_replies - 1, replies);
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

static bool exchange_ipi(const ApMailbox* ap, uint32_t round, uint32_t replies) {
  uint64_t start;
  if (clock_now_ns(&start) != CLOCK_OK ||
      hal_local_apic_send_ipi(ap->lapic_id, HAL_IPI_PROBE) != HAL_IPI_OK) {
    return false;
  }
  const uint32_t* received = &s_targets[s_bsp_id]->ipi_received;
  for (;;) {
    // No running timer yet on the BSP. Poll with brief IRQ windows rather
    // than HLT, so a missing reply cannot hang the deadline loop.
    cpu_irq_enable();
    x64_cpu_relax();
    (void)cpu_irq_save();
    uint32_t observed = x64_ap_load_state(received);
    if (observed >= replies) {
      return (observed == replies && x64_ap_load_state(&ap->ipi_returned) == round) != 0;
    }
    uint64_t now;
    if (x64_ap_load_state(&ap->state) != AP_ONLINE || clock_now_ns(&now) != CLOCK_OK ||
        now - start >= k_ipi_timeout_ns) {
      return false;
    }
  }
}

static void ap_serve_ipis(ApMailbox* ap) {
  uint32_t completed = 0;
  for (;;) {
    smp_work_run(ap->lapic_id);
    // STI; HLT takes any pending IPI. The MASM probe samples RIP's continued
    // execution, regs/flags and SSE after IRETQ, before acknowledging the BSP.
    if (!cpu_probe_interrupt_return()) {
      park_ap(ap, AP_BAD_IRQ_RETURN);
    }
    uint32_t received = x64_ap_load_state(&ap->ipi_received);
    if (received == completed) {
      continue;  // A spurious IRQ cannot complete an IPI.
    }
    if (received != completed + 1) {
      park_ap(ap, AP_BAD_IRQ_RETURN);
    }
    completed = received;
    x64_ap_store_state(&ap->ipi_returned, completed);
    if (hal_local_apic_send_ipi(s_bsp_id, HAL_IPI_PROBE) != HAL_IPI_OK) {
      park_ap(ap, AP_IPI_SEND_FAILED);
    }
  }
}

static void park_ap(ApMailbox* ap, ApState state) {
  x64_ap_store_state(&ap->state, (uint32_t)state);
  hal_halt();
}
