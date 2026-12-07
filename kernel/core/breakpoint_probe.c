// SPDX-License-Identifier: MIT
#include "breakpoint_probe.h"

#include <stdbool.h>
#include <stdint.h>

#include "../arch/x86_64/cpu_internal.h"
#include "lumira/cpu.h"
#include "lumira/irq_state.h"

typedef struct BreakpointProbe {
  uintptr_t observed_stack;
  unsigned int hits;
  bool armed;
} BreakpointProbe;

static BreakpointProbe s_probes[UINT8_MAX];

static bool observe_breakpoint(const CpuBreakpoint* breakpoint);

bool kernel_breakpoint_probe_bind(void) {
  return cpu_bind_breakpoint(observe_breakpoint);
}

bool kernel_breakpoint_probe_run(void) {
  uint32_t processor = cpu_xapic_id();
  if (processor >= UINT8_MAX) {
    return false;
  }
  CpuIrqState irq = cpu_irq_save();
  BreakpointProbe* probe = &s_probes[processor];
  *probe = (BreakpointProbe){.armed = true};
  uintptr_t stack = x64_breakpoint_probe_once();
  probe->armed = false;
  bool resumed =
      (stack != 0 && stack == probe->observed_stack && probe->hits == 1 && !cpu_irq_enabled()) != 0;
  cpu_irq_restore(irq);
  return resumed;
}

static bool observe_breakpoint(const CpuBreakpoint* breakpoint) {
  // The breakpoint entry delivers a synchronous snapshot from INT3. The
  // saved IF/DF/CF are set, while the callback itself runs with IF and DF clear.
  static const uint64_t k_probe_flags = UINT64_C(0x601);
  BreakpointProbe* probe = &s_probes[breakpoint->processor];
  if (!probe->armed || probe->hits != 0 || x64_legacy_state_supported() == 0 ||
      breakpoint->next_instruction != (uintptr_t)k_x64_breakpoint_probe_resume ||
      (breakpoint->flags & k_probe_flags) != k_probe_flags) {
    return false;
  }
  probe->observed_stack = breakpoint->stack_pointer;
  ++probe->hits;
  return true;
}
