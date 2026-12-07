// SPDX-License-Identifier: MIT
#include "input_startup.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "address_windows.h"
#include "lumira/acpi.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/input.h"
#include "lumira/io_apic.h"
#include "lumira/local_apic.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/ps2.h"
#include "lumira/scheduler.h"
#include "lumira/vmm.h"
#include "startup.h"

enum {
  ISA_KEYBOARD = 1,
  ISA_MOUSE = 12,
};

static const uint64_t k_io_apic_window = KERNEL_WINDOW_IO_APIC;
static bool s_present;
static bool s_routable;
static AcpiIsaRoute s_keyboard;
static AcpiIsaRoute s_mouse;
static Scheduler* s_scheduler;
static KernelEvent* s_event;
static bool s_logged_key;
static bool s_logged_pointer;

static bool map_controllers(Vmm* virtual_memory,
                            const PlatformBootInfo* platform,
                            const MemoryRange* ranges,
                            size_t count);
static bool arm_interrupts(Scheduler* scheduler, KernelEvent* wake);
static void mask_ps2(void);
static void keyboard_interrupt(void);
static void mouse_interrupt(void);
static void handle_interrupt(bool auxiliary);

void kernel_input_prepare(Vmm* virtual_memory,
                          const PlatformBootInfo* platform,
                          const MemoryRange* ranges,
                          size_t count) {
  s_present = platform->i8042;
  if (!s_present || platform->interrupts.count == 0) {
    return;
  }
  s_keyboard = platform->interrupts.isa[ISA_KEYBOARD];
  s_mouse = platform->interrupts.isa[ISA_MOUSE];
  if (!map_controllers(virtual_memory, platform, ranges, count) || s_keyboard.gsi == s_mouse.gsi) {
    static const char k_unavailable[] = "INPUT:IOAPIC:UNAVAILABLE\r\n";
    diag_write(k_unavailable, sizeof k_unavailable - 1);
    return;
  }
  s_routable = true;
}

bool kernel_input_start(Scheduler* scheduler, KernelEvent* wake) {
  if (!s_present) {
    static const char k_unavailable[] = "INPUT:PS2:UNAVAILABLE\r\n";
    diag_write(k_unavailable, sizeof k_unavailable - 1);
    return false;
  }
  Ps2Status status = ps2_initialize();
  if (status != PS2_OK) {
    static const char k_failure[] = "INPUT:PS2:FAIL=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
    return false;
  }
  if (s_routable && wake != NULL && arm_interrupts(scheduler, wake)) {
    static const char k_irq[] = "INPUT:IRQ:READY\r\n";
    diag_write(k_irq, sizeof k_irq - 1);
  } else {
    static const char k_poll[] = "INPUT:PS2:POLL\r\n";
    diag_write(k_poll, sizeof k_poll - 1);
  }
  return true;
}

void kernel_input_stop(void) {
  if (s_event == NULL) {
    return;
  }
  mask_ps2();
  s_event = NULL;
}

Ps2ReadResult kernel_input_read(InputEvent* out_event) {
  Ps2ReadResult result = ps2_read(out_event);
  if (result == PS2_EVENT && s_event != NULL) {
    if (out_event->kind == INPUT_KEY && !s_logged_key) {
      static const char k_keyboard[] = "INPUT:IRQ:KEYBOARD:OK\r\n";
      diag_write(k_keyboard, sizeof k_keyboard - 1);
      s_logged_key = true;
    }
    if (out_event->kind == INPUT_POINTER && !s_logged_pointer) {
      static const char k_mouse[] = "INPUT:IRQ:MOUSE:OK\r\n";
      diag_write(k_mouse, sizeof k_mouse - 1);
      s_logged_pointer = true;
    }
  }
  return result;
}

bool kernel_input_interrupt_driven(void) {
  return s_event != NULL;
}

static bool map_controllers(Vmm* virtual_memory,
                            const PlatformBootInfo* platform,
                            const MemoryRange* ranges,
                            size_t count) {
  HalIoApicMapping mappings[ACPI_MAX_IO_APICS];
  uint64_t local = hal_local_apic_physical();
  size_t used = 0;
  size_t controllers = platform->interrupts.count;
  for (; used < controllers; ++used) {
    const AcpiIoApic* unit = &platform->interrupts.io_apics[used];
    uint64_t address = k_io_apic_window + (used * PMM_PAGE_SIZE);
    if (unit->physical == local || unit->physical == platform->hpet.physical ||
        !kernel_map_device(virtual_memory, address, unit->physical, ranges, count)) {
      break;
    }
    mappings[used] = (HalIoApicMapping){(uintptr_t)address, unit->gsi_base, unit->id};
  }
  if (used == controllers && hal_io_apic_initialize(mappings, controllers)) {
    return true;
  }
  while (used != 0) {
    --used;
    if (vmm_unmap(virtual_memory, mappings[used].address) != VMM_OK) {
      hal_halt();
    }
  }
  return false;
}

static bool arm_interrupts(Scheduler* scheduler, KernelEvent* wake) {
  uint32_t bsp = cpu_xapic_id();
  HalIoApicRoute keyboard = {s_keyboard.gsi,
                             bsp,
                             CPU_VECTOR_PS2_KEYBOARD,
                             s_keyboard.active_low,
                             s_keyboard.level};
  HalIoApicRoute mouse = {s_mouse.gsi,
                          bsp,
                          CPU_VECTOR_PS2_MOUSE,
                          s_mouse.active_low,
                          s_mouse.level};
  if (!cpu_bind_ps2(keyboard_interrupt, mouse_interrupt) || !hal_io_apic_route(keyboard) ||
      !hal_io_apic_route(mouse)) {
    static const char k_route[] = "INPUT:IRQ:UNAVAILABLE:ROUTE\r\n";
    diag_write(k_route, sizeof k_route - 1);
    return false;
  }
  s_scheduler = scheduler;
  s_event = wake;
  if (!hal_io_apic_mask(keyboard.gsi, false) || !hal_io_apic_mask(mouse.gsi, false)) {
    static const char k_unmask[] = "INPUT:IRQ:UNAVAILABLE:UNMASK\r\n";
    diag_write(k_unmask, sizeof k_unmask - 1);
    kernel_input_stop();
    return false;
  }
  Ps2Status port_status = ps2_enable_interrupts();
  if (port_status != PS2_OK) {
    static const char k_port[] = "INPUT:IRQ:UNAVAILABLE:8042=";
    diag_value(k_port, sizeof k_port - 1, (uint64_t)port_status);
    kernel_input_stop();
    return false;
  }
  return true;
}

static void mask_ps2(void) {
  bool keyboard = hal_io_apic_mask(s_keyboard.gsi, true);
  bool mouse = hal_io_apic_mask(s_mouse.gsi, true);
  if (!keyboard || !mouse) {
    hal_halt();
  }
}

static void keyboard_interrupt(void) {
  handle_interrupt(false);
}

static void mouse_interrupt(void) {
  handle_interrupt(true);
}

static void handle_interrupt(bool auxiliary) {
  bool event = ps2_interrupt(auxiliary);
  hal_local_apic_eoi();
  if (event && s_event != NULL &&
      scheduler_event_signal_from_irq(s_scheduler, s_event) != SCHEDULER_OK) {
    hal_halt();
  }
}
