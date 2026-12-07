// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

// BSP, IF=0, on the loader root. All AP mappings are prepared in the kernel
// root before publishing the first AP. Stacks stay resident after publication.
[[nodiscard]] bool
kernel_smp_launch(VmArena* arena, const Vmm* vmm, uintptr_t apic_mapping, uint64_t apic_physical);
// BSP, IF=0, with the kernel root and system clock initialized. Binds remote
// invalidation before other CPUs can begin to consume mutable mappings.
[[nodiscard]] bool kernel_smp_wait(Vmm* vmm);
// BSP, after rendezvous. Returns a private copy of the online topology.
[[nodiscard]] bool kernel_smp_copy_topology(BootCpuTopology* out_topology);

// Private architecture entry points. Both use Microsoft x64 and never return.
[[noreturn]] void smp_secondary_bootstrap(void* context);
[[noreturn]] void smp_secondary_online(void* context);
