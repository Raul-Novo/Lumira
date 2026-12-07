// SPDX-License-Identifier: MIT
#include "smp_tlb.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/paging.h"
#include "../arch/x86_64/smp_state.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/vmm.h"

typedef enum TlbCommand {
  TLB_INVALIDATE,
  TLB_VERIFY_READ,
} TlbCommand;

typedef struct TlbReply {
  uint32_t completed;
  volatile uint64_t value;
} TlbReply;

static const uint64_t k_timeout_ns = UINT64_C(1000000000);
// One BSP writer, one request in flight. Each AP only writes its own reply.
// Locked generation publication orders the PTE and payload before the IPI.
static uint32_t s_generation;
static volatile uint64_t s_root;
static volatile uint64_t s_address;
static volatile TlbCommand s_command;
static TlbReply s_replies[UINT8_MAX];
static uint32_t s_targets[BOOT_MAX_CPUS - 1];
static size_t s_count;
static uint64_t s_receipts;

static void shootdown(uint64_t root, uint64_t address);
static void exchange(uint64_t address, TlbCommand command);
[[noreturn]] static void fail(const char* reason, size_t length, uint32_t target);

bool smp_tlb_bind(Vmm* vmm, const BootCpuTopology* topology) {
  VmmStats stats;
  if (topology == NULL || topology->count == 0 || topology->count > BOOT_MAX_CPUS ||
      topology->bsp_index >= topology->count || s_root != 0 || cpu_irq_enabled() ||
      vmm_get_stats(vmm, &stats) != VMM_OK || stats.root_physical == 0 ||
      vmm_bind_shootdown(vmm, shootdown) != VMM_OK) {
    return false;
  }
  s_root = stats.root_physical;
  for (size_t i = 0; i < topology->count; ++i) {
    if (i != topology->bsp_index) {
      s_targets[s_count++] = topology->lapic_ids[i];
    }
  }
  return true;
}

void smp_tlb_receive(uint32_t receiver) {
  if (receiver >= UINT8_MAX) {
    hal_halt();
  }
  const uint32_t generation = x64_ap_load_state(&s_generation);
  TlbReply* reply = &s_replies[receiver];
  if (generation == x64_ap_load_state(&reply->completed)) {
    return;
  }
  if (x64_paging_root() != s_root) {
    hal_halt();
  }
  const uint64_t address = s_address;
  switch (s_command) {
    case TLB_INVALIDATE:
      x64_paging_invalidate(address);
      break;
    case TLB_VERIFY_READ:
      reply->value = *(volatile const uint64_t*)(uintptr_t)address;
      break;
    default:
      hal_halt();
  }
  // The receiver cannot retire this generation before INVLPG or the load.
  x64_ap_store_state(&reply->completed, generation);
}

bool smp_tlb_verify_read(uint64_t address, uint64_t expected) {
  if (s_root == 0 || cpu_irq_enabled() || x64_paging_root() != s_root ||
      address % sizeof(uint64_t) != 0) {
    return false;
  }
  exchange(address, TLB_VERIFY_READ);
  for (size_t i = 0; i < s_count; ++i) {
    uint32_t target = s_targets[i];
    if (s_replies[target].value != expected) {
      static const char k_value[] = "VMM:TLB:VALUE=";
      static const char k_read[] = "VMM:TLB:FAIL:READ=";
      diag_value(k_value, sizeof k_value - 1, s_replies[target].value);
      diag_value(k_read, sizeof k_read - 1, target);
      return false;
    }
  }
  static const char k_read_aps[] = "VMM:TLB:READ_APS=";
  diag_value(k_read_aps, sizeof k_read_aps - 1, s_count);
  return true;
}

uint64_t smp_tlb_receipts(void) {
  return s_receipts;
}

static void shootdown(uint64_t root, uint64_t address) {
  if (root != s_root || x64_paging_root() != root || cpu_irq_enabled()) {
    static const char k_context[] = "VMM:TLB:FAIL:CONTEXT=";
    fail(k_context, sizeof k_context - 1, UINT32_MAX);
  }
  exchange(address, TLB_INVALIDATE);
  s_receipts += s_count;
}

static void exchange(uint64_t address, TlbCommand command) {
  if (s_count == 0) {
    return;
  }
  static const char k_clock[] = "VMM:TLB:FAIL:CLOCK=";
  static const char k_send[] = "VMM:TLB:FAIL:SEND=";
  static const char k_ack[] = "VMM:TLB:FAIL:ACK=";
  uint64_t start;
  if (clock_now_ns(&start) != CLOCK_OK) {
    fail(k_clock, sizeof k_clock - 1, UINT32_MAX);
  }
  s_address = address;
  s_command = command;
  // All receivers completed the previous generation. Equality remains
  // sufficient across unsigned wrap because no older request is outstanding.
  const uint32_t generation = x64_ap_load_state(&s_generation) + 1U;
  x64_ap_store_state(&s_generation, generation);
  for (size_t i = 0; i < s_count; ++i) {
    if (hal_local_apic_send_ipi(s_targets[i], HAL_IPI_TLB) != HAL_IPI_OK) {
      fail(k_send, sizeof k_send - 1, s_targets[i]);
    }
  }
  for (size_t i = 0; i < s_count; ++i) {
    uint32_t target = s_targets[i];
    while (x64_ap_load_state(&s_replies[target].completed) != generation) {
      uint64_t now;
      if (clock_now_ns(&now) != CLOCK_OK) {
        fail(k_clock, sizeof k_clock - 1, target);
      }
      if (now - start >= k_timeout_ns) {
        fail(k_ack, sizeof k_ack - 1, target);
      }
      x64_cpu_relax();
    }
  }
}

static void fail(const char* reason, size_t length, uint32_t target) {
  diag_value(reason, length, target);
  hal_halt();  // A possibly stale translation forbids reuse of the page.
}
