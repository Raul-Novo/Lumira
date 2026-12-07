// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>

#include "breakpoint_probe.h"
#include "lumira/boot.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/kernel.h"
#include "lumira/serial.h"
#include "startup.h"

static void report_boot(const BootInfo* info);

void kernel_main(void) {
  if (!serial_initialize()) {
    hal_halt();
  }
  static const char k_entry[] = "LUMIRA:ENTRY:PE32+:MSX64\r\n";
  diag_write(k_entry, sizeof k_entry - 1);
  if (!cpu_initialize()) {
    static const char k_cpu_failure[] = "LUMIRA:CPU:FAIL\r\n";
    diag_write(k_cpu_failure, sizeof k_cpu_failure - 1);
    hal_halt();
  }
  static const char k_cpu_ready[] = "CPU:TABLES:OK\r\n";
  diag_write(k_cpu_ready, sizeof k_cpu_ready - 1);
  BootInfo info;
  BootStatus status = boot_query(&info);
  if (status != BOOT_OK) {
    static const char k_failure[] = "LUMIRA:BOOT:FAIL=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_SMOKE && !kernel_breakpoint_probe_bind()) {
    static const char k_failure[] = "LUMIRA:CPU:FAIL:BREAKPOINT\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    hal_halt();
  }
  report_boot(&info);
  if (!kernel_memory_initialize(&info)) {
    static const char k_memory_failure[] = "LUMIRA:MEMORY:FAIL\r\n";
    diag_write(k_memory_failure, sizeof k_memory_failure - 1);
    hal_halt();
  }
  if (!kernel_framebuffer_draw()) {
    static const char k_display_failure[] = "FRAMEBUFFER:FAIL:DRAW\r\n";
    diag_write(k_display_failure, sizeof k_display_failure - 1);
    hal_halt();
  }
  if (!kernel_execution_smp_initialize()) {
    static const char k_smp_failure[] = "SCHEDULER:PINNED:FAIL:INIT\r\n";
    diag_write(k_smp_failure, sizeof k_smp_failure - 1);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_SMOKE && !kernel_timer_test()) {
    static const char k_timer_failure[] = "TIMER:IRQ:FAIL\r\n";
    diag_write(k_timer_failure, sizeof k_timer_failure - 1);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_SMOKE && !kernel_execution_test()) {
    static const char k_execution_failure[] = "SCHEDULER:SWITCH:FAIL\r\n";
    diag_write(k_execution_failure, sizeof k_execution_failure - 1);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_SMOKE && !kernel_execution_smp_test()) {
    static const char k_smp_failure[] = "SCHEDULER:PINNED:FAIL:TEST\r\n";
    diag_write(k_smp_failure, sizeof k_smp_failure - 1);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_SMOKE && !kernel_wait_test()) {
    static const char k_wait_failure[] = "SCHEDULER:WAIT:FAIL\r\n";
    diag_write(k_wait_failure, sizeof k_wait_failure - 1);
    hal_halt();
  }
  if ((info.test_mode == BOOT_TEST_SMOKE && !kernel_preemption_test()) ||
      (info.test_mode == BOOT_TEST_NONE && !kernel_preemption_start())) {
    static const char k_preemption_failure[] = "SCHEDULER:PREEMPT:FAIL\r\n";
    diag_write(k_preemption_failure, sizeof k_preemption_failure - 1);
    hal_halt();
  }
  if (info.test_mode == BOOT_TEST_NONE) {
    kernel_desktop_prepare(&info);
    kernel_schedule_clock_service(info.hhdm_offset);
  }
  static const char k_success[] = "LUMIRA:BOOT:OK\r\n";
  diag_write(k_success, sizeof k_success - 1);
  switch (info.test_mode) {
    case BOOT_TEST_SMOKE:
      hal_port_write32(0xf4, 0x10);
      break;
    case BOOT_TEST_BREAKPOINT:
      cpu_run_fault_test(CPU_FAULT_BREAKPOINT, 0);
    case BOOT_TEST_INVALID_OPCODE:
      cpu_run_fault_test(CPU_FAULT_INVALID_OPCODE, 0);
    case BOOT_TEST_PAGE_FAULT:
      cpu_run_fault_test(CPU_FAULT_PAGE, 0);
    case BOOT_TEST_DOUBLE_FAULT:
      cpu_run_fault_test(CPU_FAULT_DOUBLE, 0);
    case BOOT_TEST_WRITE_PROTECT:
    case BOOT_TEST_EXECUTE_PROTECT:
    case BOOT_TEST_UNMAPPED:
      kernel_memory_test_fault(info.test_mode);
    case BOOT_TEST_GUARD_LOW:
    case BOOT_TEST_GUARD_HIGH:
      kernel_guard_test_fault(info.test_mode);
    case BOOT_TEST_NONE:
      kernel_desktop_run();
  }
  hal_halt();
}

static void report_boot(const BootInfo* info) {
  static const char k_memory[] = "MEMORY:USABLE=";
  static const char k_entries[] = "MEMORY:ENTRIES=";
  static const char k_base[] = "KERNEL:VIRTUAL=";
  static const char k_width[] = "FRAMEBUFFER:WIDTH=";
  static const char k_height[] = "FRAMEBUFFER:HEIGHT=";
  static const char k_pitch[] = "FRAMEBUFFER:PITCH=";
  static const char k_bpp[] = "FRAMEBUFFER:BPP=";
  diag_value(k_memory, sizeof k_memory - 1, info->usable_bytes);
  diag_value(k_entries, sizeof k_entries - 1, info->memory_entries);
  diag_value(k_base, sizeof k_base - 1, info->kernel_virtual);
  diag_value(k_width, sizeof k_width - 1, info->framebuffer.layout.width);
  diag_value(k_height, sizeof k_height - 1, info->framebuffer.layout.height);
  diag_value(k_pitch, sizeof k_pitch - 1, info->framebuffer.layout.pitch);
  diag_value(k_bpp, sizeof k_bpp - 1, info->framebuffer.layout.bpp);
}
