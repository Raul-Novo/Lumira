// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum CpuFaultTest {
  CPU_FAULT_INVALID_OPCODE,
  CPU_FAULT_PAGE,
  CPU_FAULT_DOUBLE,
  CPU_FAULT_WRITE_PROTECT,
  CPU_FAULT_EXECUTE_PROTECT,
  CPU_FAULT_UNMAPPED,
  CPU_FAULT_BREAKPOINT,
} CpuFaultTest;

enum {
  CPU_BRAND_BYTES = 49,
  CPU_VECTOR_PS2_KEYBOARD = 0x51,
  CPU_VECTOR_PS2_MOUSE = 0x5c,
  CPU_VECTOR_LOCAL_TIMER = 0xe0,
  CPU_VECTOR_IPI = 0xe1,
  CPU_VECTOR_TLB = 0xe2,
  CPU_VECTOR_WAKE = 0xe3,
  CPU_VECTOR_LOCAL_SPURIOUS = 0xff,
};
typedef void (*CpuInterruptHandler)(void);
typedef void (*CpuTimerHandler)(bool from_user);

typedef struct CpuBreakpoint {
  uintptr_t next_instruction;
  uintptr_t stack_pointer;
  uint64_t flags;
  uint32_t processor;
} CpuBreakpoint;

typedef bool (*CpuBreakpointHandler)(const CpuBreakpoint* breakpoint);

typedef struct CpuStacks {
  uintptr_t kernel_top;
  uintptr_t double_fault_top;
  uintptr_t nmi_top;
  uintptr_t machine_check_top;
} CpuStacks;

// Once, BSP Ring 0, IF=0, after SSE/stack setup. Owns static descriptor tables.
// Returns false on repeated initialization or a hardware readback mismatch.
// No release: tables and IST stacks remain live for this CPU's lifetime.
[[nodiscard]] bool cpu_initialize(void);

// Size of the private table storage. May be queried on any CPU.
[[nodiscard]] size_t cpu_secondary_storage_size(void);
// Once per AP, IF=DF=0, in the kernel root and on its own stack. The caller
// owns and keeps the 16-byte-aligned storage and all four stacks resident.
[[nodiscard]] bool cpu_initialize_secondary(void* storage, size_t size, const CpuStacks* stacks);

// Initial hardware ID for an enabled xAPIC CPU, or UINT32_MAX if unsupported.
[[nodiscard]] uint32_t cpu_xapic_id(void);
// Raw processor brand of the current CPU. Caller supplies CPU_BRAND_BYTES
// writable bytes. Appends a terminator. False leaves the output unchanged.
[[nodiscard]] bool cpu_brand(char* out_brand);

// One system-wide timer binding on the BSP. IF=0 and legacy x87/SSE state.
// Dispatch runs on the CPU whose local timer raised the interrupt.
// Handler runs with IF/DF clear. It acknowledges the source before returning
// or allowing a switch to a different thread. Its frame lives on the IRQ stack.
[[nodiscard]] bool cpu_bind_local_timer(CpuTimerHandler handler);
// Suspend the current user timer frame after EOI. Returns when it is resumed.
// Only the user-origin local timer handler may call this, with IF=0.
void cpu_suspend_user(void);
// One system-wide set of bindings, published with IF=0 before AP release.
// Dispatch runs on the receiving CPU with IF/DF clear.
[[nodiscard]] bool
cpu_bind_ipis(CpuInterruptHandler probe, CpuInterruptHandler tlb, CpuInterruptHandler wake);

// BSP, IF=0. Bind the fixed IRQ paths before the IOAPIC can deliver them.
[[nodiscard]] bool cpu_bind_ps2(CpuInterruptHandler keyboard, CpuInterruptHandler mouse);

// BSP, IF=0, once before AP release. The callback remains resident and may
// run on multiple CPUs. It borrows a read-only snapshot on the interrupted
// stack and returns true to resume at the saved RIP. Return with IF clear;
// the callback must not block, reenable IRQs, or retain the snapshot.
[[nodiscard]] bool cpu_bind_breakpoint(CpuBreakpointHandler handler);

// Diagnostic only. Enables IRQs for one HLT, then verifies the resumed state
// and returns with IF=0. A configured, live interrupt source is a precondition.
[[nodiscard]] bool cpu_probe_interrupt_return(void);

// Explicit QEMU-only negative test. Never returns; modifies IDT for double fault.
// Address is zero for the original tests, or the controlled mapping to test.
[[noreturn]] void cpu_run_fault_test(CpuFaultTest test, uint64_t address);
