// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#include "user_probe.h"

// Normalized hardware frame after MASM pushes vector and optional zero error.
// Used for exceptions and the returning software interrupt gates.
typedef struct X64ExceptionFrame {
  uint64_t vector;
  uint64_t error;
  uint64_t instruction;
  uint64_t code_segment;
  uint64_t flags;
  uint64_t stack;
  uint64_t stack_segment;
} X64ExceptionFrame;

// Immediately below the normalized frame in x64_native_call_entry.
typedef struct X64NativeRegisters {
  uint64_t rdx;
  uint64_t rcx;
  uint64_t rax;
} X64NativeRegisters;

typedef struct X64IrqFrame {
  uint64_t instruction;
  uint64_t code_segment;
  uint64_t flags;
  uint64_t stack;
  uint64_t stack_segment;
} X64IrqFrame;

extern unsigned char x64_boot_stack_top[];
extern void (*const k_x64_vector_entries[256])(void);
extern const unsigned char k_x64_test_ud2_site[];
extern const unsigned char k_x64_test_page_site[];
extern const unsigned char k_x64_test_write_site[];
extern const unsigned char k_x64_test_read_site[];
extern const unsigned char k_x64_test_breakpoint_resume[];
extern const unsigned char k_x64_breakpoint_probe_resume[];
uintptr_t x64_breakpoint_probe_once(void);
void x64_breakpoint_entry(void);
void x64_native_call_entry(void);
void x64_native_call_dispatch(const X64ExceptionFrame* frame, X64NativeRegisters* registers);
void x64_breakpoint_dispatch(const X64ExceptionFrame* frame);
void x64_user_enter(uintptr_t entry,
                    uintptr_t stack,
                    uintptr_t argument,
                    X64UserSaved* volatile* out_resume,
                    uint64_t flags);
void x64_user_swap(const X64UserSaved* next, X64UserSaved* volatile* outgoing);
[[noreturn]] void x64_user_leave(const X64UserSaved* resume);
void x64_irq_ps2_keyboard_entry(void);
void x64_irq_ps2_mouse_entry(void);
void x64_irq_ps2_keyboard_dispatch(void);
void x64_irq_ps2_mouse_dispatch(void);
void x64_irq_timer_entry(void);
void x64_irq_spurious_entry(void);
void x64_irq_timer_dispatch(const X64IrqFrame* frame);
void x64_irq_ipi_entry(void);
void x64_irq_ipi_dispatch(void);
void x64_irq_tlb_entry(void);
void x64_irq_tlb_dispatch(void);
void x64_irq_wake_entry(void);
void x64_irq_wake_dispatch(void);
unsigned int x64_legacy_state_supported(void);
unsigned int x64_irq_probe_once(void);
[[noreturn]] void x64_context_entry(void);

// Private Microsoft ABI; all operands are readable/writable fixed-size buffers.
void x64_load_tables(const unsigned char* gdtr, const unsigned char* idtr);
void x64_read_tables(unsigned char* out_state);
[[noreturn]] void x64_test_breakpoint(void);
[[noreturn]] void x64_test_ud2(void);
[[noreturn]] void x64_test_page(void);
[[noreturn]] void x64_test_write(uint64_t address);
[[noreturn]] void x64_test_read(uint64_t address);
[[noreturn]] void x64_test_execute(uint64_t address);
[[noreturn]] void x64_exception_dispatch(const X64ExceptionFrame* frame,
                                         uint64_t fault_address,
                                         uint64_t accumulator);
