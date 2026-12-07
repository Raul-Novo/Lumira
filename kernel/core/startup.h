// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/acpi.h"
#include "lumira/boot.h"
#include "lumira/heap.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/scheduler.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

typedef struct PlatformBootInfo {
  AcpiHpet hpet;
  bool i8042;
  AcpiInterrupts interrupts;
} PlatformBootInfo;

// Core orchestration, not a memory-manager interface. BSP, IF=0, once.
[[nodiscard]] bool kernel_memory_initialize(const BootInfo* info);
[[nodiscard]] bool kernel_virtual_initialize(const BootInfo* info,
                                             Pmm* physical,
                                             const MemoryRange* ranges,
                                             size_t count);
[[nodiscard]] bool kernel_framebuffer_prepare(const BootInfo* info,
                                              Vmm* virtual_memory,
                                              const MemoryRange* ranges,
                                              size_t count);
[[nodiscard]] bool kernel_framebuffer_draw(void);
// Install the optional immutable module while the loader's HHDM is still live.
[[nodiscard]] bool kernel_wallpaper_prepare(const BootInfo* info,
                                            Vmm* virtual_memory,
                                            const MemoryRange* ranges,
                                            size_t count,
                                            uint64_t image_size);
const FrameBgrImage* kernel_wallpaper_get(void);
const Framebuffer* kernel_framebuffer_target(void);
void kernel_desktop_prepare(const BootInfo* info);
[[noreturn]] void kernel_desktop_run(void);
KernelHeap* kernel_heap_get(void);
[[noreturn]] void kernel_memory_test_fault(BootTestMode mode);
[[nodiscard]] bool
kernel_arena_prepare(Pmm* physical, Vmm* virtual_memory, uint64_t direct_map, VmArena** out_arena);
[[nodiscard]] bool
kernel_arena_initialize(const BootInfo* info, Pmm* physical, Vmm* virtual_memory);
[[noreturn]] void kernel_guard_test_fault(BootTestMode mode);
[[nodiscard]] bool
kernel_heap_initialize(VmArena* arena, Pmm* physical, Vmm* virtual_memory, bool run_test);
[[nodiscard]] bool kernel_timer_initialize(void);
[[nodiscard]] bool kernel_timer_test(void);
[[nodiscard]] bool kernel_timer_calibrate(void);
[[nodiscard]] bool kernel_timer_calibrate_secondaries(void);
[[nodiscard]] bool kernel_map_device(Vmm* virtual_memory,
                                     uint64_t window,
                                     uint64_t physical,
                                     const MemoryRange* ranges,
                                     size_t count);
[[nodiscard]] bool kernel_platform_discover(const BootInfo* info,
                                            const MemoryRange* ranges,
                                            size_t count,
                                            PlatformBootInfo* out_platform);
[[nodiscard]] bool kernel_clock_initialize(Vmm* virtual_memory,
                                           const AcpiHpet* hpet,
                                           const MemoryRange* ranges,
                                           size_t count);
[[nodiscard]] bool
kernel_execution_initialize(VmArena* arena, KernelHeap* heap, Pmm* physical, Vmm* virtual_memory);
void kernel_schedule_clock_service(uint64_t direct_map);
[[nodiscard]] bool kernel_execution_smp_initialize(void);
[[nodiscard]] Scheduler* kernel_scheduler_get(void);
[[nodiscard]] bool kernel_execution_test(void);
[[nodiscard]] bool kernel_execution_smp_test(void);
[[nodiscard]] bool kernel_wait_test(void);
[[nodiscard]] bool kernel_preemption_start(void);
[[nodiscard]] bool kernel_preemption_test(void);
