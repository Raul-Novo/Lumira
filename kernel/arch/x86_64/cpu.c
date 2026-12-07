// SPDX-License-Identifier: MIT
#include "lumira/cpu.h"

#include <stddef.h>
#include <stdint.h>

#include "cpu_internal.h"
#include "lumira/bytes.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/user_service.h"
#include "user_probe.h"

typedef struct X64InterruptGate {
  uint16_t offset_low;
  uint16_t selector;
  uint8_t ist;
  uint8_t attributes;
  uint16_t offset_middle;
  uint32_t offset_high;
  uint32_t reserved;
} X64InterruptGate;

enum {
  CPU_KERNEL_CODE = 0x08,
  CPU_KERNEL_DATA = 0x10,
  CPU_TSS_SELECTOR = 0x18,
  CPU_USER_DATA = 0x2b,
  CPU_USER_CODE = 0x33,
  CPU_TSS_RSP0 = 4,
  CPU_GATE_KERNEL = 0x8e,
  CPU_GATE_USER = 0xee,
  CPU_TSS_SIZE = 104,
  CPU_IST_SIZE = 16384,
  CPU_VECTOR_NMI = 2,
  CPU_VECTOR_BREAKPOINT = 3,
  CPU_VECTOR_INVALID_OPCODE = 6,
  CPU_VECTOR_DOUBLE_FAULT = 8,
  CPU_VECTOR_PAGE_FAULT = 14,
  CPU_VECTOR_MACHINE_CHECK = 18,
};

typedef struct CpuTables {
  volatile uint64_t gdt[7];
  unsigned char tss[CPU_TSS_SIZE];
  __declspec(align(16)) volatile X64InterruptGate idt[256];
} CpuTables;

static CpuTables s_bsp_tables;
__declspec(align(16)) static unsigned char s_double_fault_stack[CPU_IST_SIZE];
__declspec(align(16)) static unsigned char s_nmi_stack[CPU_IST_SIZE];
__declspec(align(16)) static unsigned char s_machine_check_stack[CPU_IST_SIZE];
static bool s_is_initialized;
static bool s_test_is_active;
static CpuFaultTest s_test;
static uint64_t s_test_address;
static const X64UserCall* s_active_user_call;
static X64UserExit* volatile s_user_exit;
static X64UserSaved* volatile s_user_resume;
static X64UserSaved** s_user_suspended;
static const X64IrqFrame* s_user_timer;
static uintptr_t s_user_kernel_top;
static CpuTimerHandler s_local_timer_handler;
static CpuInterruptHandler s_ipi_handler;
static CpuInterruptHandler s_tlb_handler;
static CpuInterruptHandler s_wake_handler;
static CpuInterruptHandler s_ps2_keyboard_handler;
static CpuInterruptHandler s_ps2_mouse_handler;
static CpuBreakpointHandler s_breakpoint_handler;
// One guard per processor. IRQs stay masked throughout callback delivery.
static volatile bool s_breakpoint_active[UINT8_MAX];

static_assert(sizeof(X64InterruptGate) == 16, "IDT gate size");
static_assert(_Alignof(CpuTables) == 16, "CPU tables alignment");
static_assert(offsetof(X64InterruptGate, selector) == 2, "IDT selector offset");
static_assert(offsetof(X64InterruptGate, ist) == 4, "IDT IST offset");
static_assert(offsetof(X64InterruptGate, attributes) == 5, "IDT attributes offset");
static_assert(offsetof(X64InterruptGate, offset_middle) == 6, "IDT middle offset");
static_assert(offsetof(X64InterruptGate, offset_high) == 8, "IDT high offset");
static_assert(offsetof(X64InterruptGate, reserved) == 12, "IDT reserved offset");
static_assert(sizeof(X64IrqFrame) == 40, "IRQ hardware frame size");
static_assert(offsetof(X64IrqFrame, code_segment) == 8, "IRQ saved CS offset");
static_assert(sizeof(X64ExceptionFrame) == 56, "Normalized frame size");
static_assert(offsetof(X64ExceptionFrame, instruction) == 16, "Hardware RIP offset");
static_assert(offsetof(X64ExceptionFrame, stack) == 40, "Hardware RSP offset");
static_assert(sizeof(X64NativeRegisters) == 24, "Native registers size");
static_assert(offsetof(X64NativeRegisters, rdx) == 0, "Native RDX offset");
static_assert(offsetof(X64NativeRegisters, rcx) == 8, "Native RCX offset");
static_assert(offsetof(X64NativeRegisters, rax) == 16, "Native RAX offset");

static void store_le(unsigned char* bytes, size_t size, uint64_t value);
static bool load_tables(CpuTables* tables, const CpuStacks* stacks);
static void prepare_tss(CpuTables* tables, const CpuStacks* stacks);
static void prepare_idt(CpuTables* tables);
static uintptr_t vector_entry(size_t vector);
static bool on_bsp_tables(void);
static bool fault_is_expected(const X64ExceptionFrame* frame, uint64_t fault_address);
static bool memory_fault_is_expected(const X64ExceptionFrame* frame, uint64_t fault_address);
static bool user_probe_valid(const X64UserCall* call);
static bool owns_user_frame(const X64ExceptionFrame* frame);
static void suspend_user_slice(void);
[[noreturn]] static void
leave_user(const X64ExceptionFrame* frame, uint64_t address, uint64_t code, bool completed);
static void
try_leave_user(const X64ExceptionFrame* frame, uint64_t fault_address, uint64_t accumulator);

bool cpu_initialize(void) {
  if (s_is_initialized) {
    return false;
  }
  CpuStacks stacks = {
      (uintptr_t)x64_boot_stack_top,
      (uintptr_t)(s_double_fault_stack + sizeof s_double_fault_stack),
      (uintptr_t)(s_nmi_stack + sizeof s_nmi_stack),
      (uintptr_t)(s_machine_check_stack + sizeof s_machine_check_stack),
  };
  s_is_initialized = load_tables(&s_bsp_tables, &stacks);
  return s_is_initialized;
}

size_t cpu_secondary_storage_size(void) {
  return sizeof(CpuTables);
}

bool cpu_initialize_secondary(void* storage, size_t size, const CpuStacks* stacks) {
  if (storage == NULL || storage == &s_bsp_tables || size < sizeof(CpuTables) ||
      (uintptr_t)storage % _Alignof(CpuTables) != 0 || stacks == NULL ||
      x64_legacy_state_supported() == 0) {
    return false;
  }
  return load_tables(storage, stacks);
}

bool cpu_bind_local_timer(CpuTimerHandler handler) {
  if (!s_is_initialized || s_local_timer_handler != NULL || handler == NULL ||
      x64_legacy_state_supported() == 0) {
    return false;
  }
  s_local_timer_handler = handler;
  return true;
}

bool cpu_probe_interrupt_return(void) {
  return (x64_legacy_state_supported() != 0 && x64_irq_probe_once() != 0) != 0;
}

bool cpu_bind_ipis(CpuInterruptHandler probe, CpuInterruptHandler tlb, CpuInterruptHandler wake) {
  if (!s_is_initialized || s_ipi_handler != NULL || probe == NULL || tlb == NULL || wake == NULL ||
      x64_legacy_state_supported() == 0) {
    return false;
  }
  s_ipi_handler = probe;
  s_tlb_handler = tlb;
  s_wake_handler = wake;
  return true;
}

bool cpu_bind_ps2(CpuInterruptHandler keyboard, CpuInterruptHandler mouse) {
  if (!s_is_initialized || s_ps2_keyboard_handler != NULL || keyboard == NULL || mouse == NULL ||
      x64_legacy_state_supported() == 0 || !on_bsp_tables()) {
    return false;
  }
  s_ps2_keyboard_handler = keyboard;
  s_ps2_mouse_handler = mouse;
  return true;
}

bool cpu_bind_breakpoint(CpuBreakpointHandler handler) {
  if (!s_is_initialized || handler == NULL || s_breakpoint_handler != NULL ||
      x64_legacy_state_supported() == 0 || !on_bsp_tables()) {
    return false;
  }
  s_breakpoint_handler = handler;
  return true;
}

void x64_breakpoint_dispatch(const X64ExceptionFrame* frame) {
  uint32_t processor = cpu_xapic_id();
  CpuBreakpointHandler handler = s_breakpoint_handler;
  if (handler == NULL || processor >= UINT8_MAX || frame->vector != CPU_VECTOR_BREAKPOINT ||
      frame->error != 0 || frame->code_segment != CPU_KERNEL_CODE ||
      s_breakpoint_active[processor]) {
    x64_exception_dispatch(frame, 0, 0);
  }
  CpuBreakpoint breakpoint = {(uintptr_t)frame->instruction,
                              (uintptr_t)frame->stack,
                              frame->flags,
                              processor};
  s_breakpoint_active[processor] = true;
  bool handled = handler(&breakpoint);
  if (!handled || cpu_irq_enabled()) {
    (void)cpu_irq_save();
    x64_exception_dispatch(frame, 0, 0);
  }
  s_breakpoint_active[processor] = false;
}

void x64_irq_ps2_keyboard_dispatch(void) {
  if (s_ps2_keyboard_handler == NULL || !on_bsp_tables()) {
    hal_halt();
  }
  s_ps2_keyboard_handler();
}

void x64_irq_ps2_mouse_dispatch(void) {
  if (s_ps2_mouse_handler == NULL || !on_bsp_tables()) {
    hal_halt();
  }
  s_ps2_mouse_handler();
}

void x64_irq_timer_dispatch(const X64IrqFrame* frame) {
  CpuTimerHandler handler = s_local_timer_handler;
  if (handler == NULL) {
    hal_halt();
  }
  if ((frame->code_segment & 3U) != 3U) {
    handler(false);
    return;
  }
  if (!on_bsp_tables() || s_user_suspended == NULL || frame->code_segment != CPU_USER_CODE ||
      frame->stack_segment != CPU_USER_DATA ||
      (uintptr_t)frame != s_user_kernel_top - sizeof *frame) {
    hal_halt();
  }
  s_user_timer = frame;
  handler(true);
  s_user_timer = NULL;
}

void cpu_suspend_user(void) {
  if (!on_bsp_tables() || s_user_timer == NULL) {
    hal_halt();
  }
  // The APIC has already issued EOI.
  suspend_user_slice();
}

static void suspend_user_slice(void) {
  if (s_user_suspended == NULL || s_user_resume == NULL || *s_user_suspended != NULL ||
      cpu_irq_enabled()) {
    hal_halt();
  }
  // Keep the gate continuation on RSP0 until the root and lease are restored.
  x64_user_swap(s_user_resume, s_user_suspended);
}

void x64_irq_ipi_dispatch(void) {
  CpuInterruptHandler handler = s_ipi_handler;
  if (handler == NULL) {
    hal_halt();
  }
  handler();
}

void x64_irq_tlb_dispatch(void) {
  CpuInterruptHandler handler = s_tlb_handler;
  if (handler == NULL) {
    hal_halt();
  }
  handler();
}

void x64_irq_wake_dispatch(void) {
  CpuInterruptHandler handler = s_wake_handler;
  if (handler == NULL) {
    hal_halt();
  }
  handler();
}

void cpu_run_fault_test(CpuFaultTest test, uint64_t address) {
  if (!s_is_initialized || s_test_is_active) {
    hal_halt();
  }
  s_test = test;
  s_test_address = address;
  s_test_is_active = true;
  switch (test) {
    case CPU_FAULT_BREAKPOINT:
      x64_test_breakpoint();
    case CPU_FAULT_INVALID_OPCODE:
      x64_test_ud2();
    case CPU_FAULT_DOUBLE:
      // #NP while delivering #PF escalates to #DF; its gate uses IST1.
      s_bsp_tables.idt[CPU_VECTOR_PAGE_FAULT].attributes = 0x0e;
      x64_test_page();
    case CPU_FAULT_PAGE:
      x64_test_page();
    case CPU_FAULT_WRITE_PROTECT:
      x64_test_write(address);
    case CPU_FAULT_EXECUTE_PROTECT:
      x64_test_execute(address);
    case CPU_FAULT_UNMAPPED:
      x64_test_read(address);
    default:
      hal_halt();
  }
}

bool x64_run_user_probe(const X64UserCall* call, X64UserExit* out_exit) {
  X64UserSaved* suspended = NULL;
  return x64_run_user_slice(call, false, &suspended, out_exit);
}

bool x64_run_user_slice(const X64UserCall* call,
                        bool interruptible,
                        X64UserSaved** suspended,
                        X64UserExit* out_exit) {
  if (!s_is_initialized || call == NULL || suspended == NULL || out_exit == NULL ||
      x64_legacy_state_supported() == 0 || !on_bsp_tables() || s_user_exit != NULL ||
      !user_probe_valid(call)) {
    return false;
  }
  const X64UserSaved* next = *suspended;
  if (next != NULL && (!interruptible || (uintptr_t)next < call->kernel_base ||
                       (uintptr_t)next >= call->kernel_top || (uintptr_t)next % 16 != 0)) {
    return false;
  }
  uint64_t old_rsp0 = bytes_read_le(s_bsp_tables.tss + CPU_TSS_RSP0, 8);
  s_user_kernel_top = call->kernel_top;
  store_le(s_bsp_tables.tss + CPU_TSS_RSP0, 8, call->kernel_top);
  s_active_user_call = call;
  s_user_exit = out_exit;
  s_user_suspended = interruptible ? suspended : NULL;
  const size_t gate = call->service != NULL ? X64_NATIVE_CALL_VECTOR : X64_USER_PROBE_VECTOR;
  s_bsp_tables.idt[gate].attributes = CPU_GATE_USER;
  if (next == NULL) {
    const uint64_t flags = interruptible ? UINT64_C(0x202) : UINT64_C(2);
    x64_user_enter(call->entry, call->stack_top, call->argument, &s_user_resume, flags);
  } else {
    *suspended = NULL;
    x64_user_swap(next, &s_user_resume);
  }
  s_bsp_tables.idt[gate].attributes = CPU_GATE_KERNEL;
  s_active_user_call = NULL;
  s_user_exit = NULL;
  s_user_resume = NULL;
  s_user_suspended = NULL;
  s_user_timer = NULL;
  store_le(s_bsp_tables.tss + CPU_TSS_RSP0, 8, old_rsp0);
  return true;
}

static bool user_probe_valid(const X64UserCall* call) {
  static const uintptr_t k_user_last = UINT64_C(0x00007fffffffffff);
  static const uintptr_t k_kernel_first = UINT64_C(0xffff800000000000);
  return (call->entry >= 4096 && call->entry <= k_user_last && call->stack_top >= 4096 &&
          call->stack_top <= k_user_last && call->stack_top % 16 == 0 &&
          call->kernel_base >= k_kernel_first && call->kernel_top >= call->kernel_base &&
          call->kernel_top - call->kernel_base >= X64_USER_KERNEL_STACK_BYTES &&
          call->kernel_top % 16 == 0 &&
          (call->service == NULL) == (call->service_context == NULL)) != 0;
}

static bool owns_user_frame(const X64ExceptionFrame* frame) {
  return (s_active_user_call != NULL && s_user_exit != NULL && s_user_resume != NULL &&
          frame->code_segment == CPU_USER_CODE && frame->stack_segment == CPU_USER_DATA &&
          (uintptr_t)frame == s_user_kernel_top - sizeof *frame) != 0;
}

[[noreturn]] static void
leave_user(const X64ExceptionFrame* frame, uint64_t address, uint64_t code, bool completed) {
  *s_user_exit = (X64UserExit){.instruction = frame->instruction,
                               .stack = frame->stack,
                               .flags = frame->flags,
                               .vector = frame->vector,
                               .error = frame->error,
                               .address = address,
                               .code = code,
                               .completed = completed};
  x64_user_leave(s_user_resume);
}

void x64_native_call_dispatch(const X64ExceptionFrame* frame, X64NativeRegisters* registers) {
  if (!on_bsp_tables() || !owns_user_frame(frame) || s_active_user_call->service == NULL ||
      frame->vector != X64_NATIVE_CALL_VECTOR || frame->error != 0 ||
      (uintptr_t)registers != (uintptr_t)frame - sizeof *registers) {
    hal_halt();
  }
  const X64UserCall* call = s_active_user_call;
  UserServiceRequest request = {registers->rax, registers->rcx, registers->rdx};
  UserServiceReply reply = call->service(call->service_context, &request);
  if (reply.action == USER_SERVICE_EXIT) {
    leave_user(frame, 0, reply.value, true);
  }
  if (reply.action == USER_SERVICE_DEFER) {
    X64UserServiceJob* job = call->job;
    if (job == NULL || job->pending) {
      hal_halt();
    }
    *job = (X64UserServiceJob){.request = request, .pending = true};
    suspend_user_slice();
    if (job->pending) {
      hal_halt();
    }
    reply = job->reply;
  }
  if (reply.action != USER_SERVICE_RETURN) {
    hal_halt();
  }
  registers->rax = reply.status;
  registers->rdx = reply.value;
}

static void
try_leave_user(const X64ExceptionFrame* frame, uint64_t fault_address, uint64_t accumulator) {
  if (!owns_user_frame(frame)) {
    return;
  }
  const bool completed =
      (frame->vector == X64_USER_PROBE_VECTOR && s_active_user_call->service == NULL) != 0;
  leave_user(frame,
             frame->vector == CPU_VECTOR_PAGE_FAULT ? fault_address : 0,
             completed ? accumulator : 0,
             completed);
}

void x64_exception_dispatch(const X64ExceptionFrame* frame,
                            uint64_t fault_address,
                            uint64_t accumulator) {
  // The BSP owns the fault harness and UART. An AP exception is terminal
  // locally and cannot report through those BSP-only services.
  if (!on_bsp_tables()) {
    hal_halt();
  }
  try_leave_user(frame, fault_address, accumulator);
  static const char k_vector[] = "EXCEPTION:VECTOR=";
  static const char k_error[] = "EXCEPTION:ERROR=";
  static const char k_rip[] = "EXCEPTION:RIP=";
  static const char k_rsp[] = "EXCEPTION:RSP=";
  static const char k_cr2[] = "EXCEPTION:CR2=";
  diag_value(k_vector, sizeof k_vector - 1, frame->vector);
  diag_value(k_error, sizeof k_error - 1, frame->error);
  diag_value(k_rip, sizeof k_rip - 1, frame->instruction);
  diag_value(k_rsp, sizeof k_rsp - 1, frame->stack);
  diag_value(k_cr2, sizeof k_cr2 - 1, fault_address);
  if (fault_is_expected(frame, fault_address)) {
    static const char k_expected[] = "LUMIRA:FAULT:EXPECTED\r\n";
    diag_write(k_expected, sizeof k_expected - 1);
    hal_port_write32(0xf4, 0x11);
  } else {
    static const char k_unexpected[] = "LUMIRA:FAULT:FATAL\r\n";
    diag_write(k_unexpected, sizeof k_unexpected - 1);
  }
  hal_halt();
}

static bool load_tables(CpuTables* tables, const CpuStacks* stacks) {
  const uintptr_t tops[] = {stacks->kernel_top,
                            stacks->double_fault_top,
                            stacks->nmi_top,
                            stacks->machine_check_top};
  for (size_t i = 0; i < sizeof tops / sizeof *tops; ++i) {
    if (tops[i] == 0 || tops[i] % 16 != 0) {
      return false;
    }
  }
  prepare_tss(tables, stacks);
  prepare_idt(tables);
  unsigned char gdtr[10];
  unsigned char idtr[10];
  store_le(gdtr, 2, sizeof tables->gdt - 1);
  store_le(gdtr + 2, 8, (uintptr_t)tables->gdt);
  store_le(idtr, 2, sizeof tables->idt - 1);
  store_le(idtr + 2, 8, (uintptr_t)tables->idt);
  x64_load_tables(gdtr, idtr);
  unsigned char state[26];
  x64_read_tables(state);
  return (bytes_read_le(state, 2) == sizeof tables->gdt - 1 &&
          bytes_read_le(state + 2, 8) == (uintptr_t)tables->gdt &&
          bytes_read_le(state + 10, 2) == sizeof tables->idt - 1 &&
          bytes_read_le(state + 12, 8) == (uintptr_t)tables->idt &&
          bytes_read_le(state + 20, 2) == CPU_TSS_SELECTOR &&
          bytes_read_le(state + 22, 2) == CPU_KERNEL_CODE &&
          bytes_read_le(state + 24, 2) == CPU_KERNEL_DATA &&
          ((tables->gdt[3] >> 40U) & 0xfU) == 0xbU) != 0;
}

static void store_le(unsigned char* bytes, size_t size, uint64_t value) {
  for (size_t i = 0; i < size; ++i) {
    bytes[i] = (unsigned char)(value & 0xffU);
    value >>= 8U;
  }
}

static void prepare_tss(CpuTables* tables, const CpuStacks* stacks) {
  for (size_t i = 0; i < sizeof tables->tss; ++i) {
    tables->tss[i] = 0;
  }
  store_le(tables->tss + CPU_TSS_RSP0, 8, stacks->kernel_top);
  store_le(tables->tss + 36, 8, stacks->double_fault_top);
  store_le(tables->tss + 44, 8, stacks->nmi_top);
  store_le(tables->tss + 52, 8, stacks->machine_check_top);
  // No I/O bitmap: offset lies beyond the descriptor limit.
  store_le(tables->tss + 102, 2, sizeof tables->tss);
  uint64_t base = (uintptr_t)tables->tss;
  tables->gdt[0] = 0;
  tables->gdt[1] = UINT64_C(0x00af9a000000ffff);
  tables->gdt[2] = UINT64_C(0x00cf92000000ffff);
  tables->gdt[3] = (sizeof tables->tss - 1) | ((base & 0xffffffU) << 16U) |
                   (UINT64_C(0x89) << 40U) | ((base & UINT64_C(0xff000000)) << 32U);
  tables->gdt[4] = base >> 32U;
  tables->gdt[CPU_USER_DATA / 8U] = UINT64_C(0x00cff2000000ffff);
  tables->gdt[CPU_USER_CODE / 8U] = UINT64_C(0x00affa000000ffff);
}

static void prepare_idt(CpuTables* tables) {
  for (size_t vector = 0; vector < 256; ++vector) {
    // x64 PE function pointers and linear addresses share the 64-bit representation.
    uintptr_t entry = vector_entry(vector);
    tables->idt[vector].offset_low = (uint16_t)(entry & 0xffffU);
    tables->idt[vector].selector = CPU_KERNEL_CODE;
    tables->idt[vector].ist = 0;
    tables->idt[vector].attributes = CPU_GATE_KERNEL;
    tables->idt[vector].offset_middle = (uint16_t)((entry >> 16U) & 0xffffU);
    tables->idt[vector].offset_high = (uint32_t)(entry >> 32U);
    tables->idt[vector].reserved = 0;
  }
  tables->idt[CPU_VECTOR_DOUBLE_FAULT].ist = 1;
  tables->idt[CPU_VECTOR_NMI].ist = 2;
  tables->idt[CPU_VECTOR_MACHINE_CHECK].ist = 3;
}

static uintptr_t vector_entry(size_t vector) {
  if (vector == CPU_VECTOR_BREAKPOINT) {
    return (uintptr_t)x64_breakpoint_entry;
  }
  if (vector == X64_NATIVE_CALL_VECTOR) {
    return (uintptr_t)x64_native_call_entry;
  }
  if (vector == CPU_VECTOR_PS2_KEYBOARD) {
    return (uintptr_t)x64_irq_ps2_keyboard_entry;
  }
  if (vector == CPU_VECTOR_PS2_MOUSE) {
    return (uintptr_t)x64_irq_ps2_mouse_entry;
  }
  if (vector == CPU_VECTOR_IPI) {
    return (uintptr_t)x64_irq_ipi_entry;
  }
  if (vector == CPU_VECTOR_TLB) {
    return (uintptr_t)x64_irq_tlb_entry;
  }
  if (vector == CPU_VECTOR_WAKE) {
    return (uintptr_t)x64_irq_wake_entry;
  }
  if (vector == CPU_VECTOR_LOCAL_TIMER) {
    return (uintptr_t)x64_irq_timer_entry;
  }
  if (vector == CPU_VECTOR_LOCAL_SPURIOUS) {
    return (uintptr_t)x64_irq_spurious_entry;
  }
  return (uintptr_t)k_x64_vector_entries[vector];
}

static bool on_bsp_tables(void) {
  unsigned char state[26];
  x64_read_tables(state);
  return bytes_read_le(state + 2, 8) == (uintptr_t)s_bsp_tables.gdt;
}

static bool fault_is_expected(const X64ExceptionFrame* frame, uint64_t fault_address) {
  if (!s_test_is_active || frame->code_segment != CPU_KERNEL_CODE ||
      ((uintptr_t)frame & 0xfU) != 8 || (frame->flags & 0x200U) != 0) {
    return false;
  }
  if (s_test == CPU_FAULT_WRITE_PROTECT || s_test == CPU_FAULT_EXECUTE_PROTECT ||
      s_test == CPU_FAULT_UNMAPPED) {
    return memory_fault_is_expected(frame, fault_address);
  }
  if (frame->error != 0) {
    return false;
  }
  switch (s_test) {
    case CPU_FAULT_BREAKPOINT:
      return (frame->vector == CPU_VECTOR_BREAKPOINT &&
              frame->instruction == (uintptr_t)k_x64_test_breakpoint_resume) != 0;
    case CPU_FAULT_INVALID_OPCODE:
      return (frame->vector == CPU_VECTOR_INVALID_OPCODE &&
              frame->instruction == (uintptr_t)k_x64_test_ud2_site) != 0;
    case CPU_FAULT_PAGE:
      return (frame->vector == CPU_VECTOR_PAGE_FAULT && fault_address == 0 &&
              frame->instruction == (uintptr_t)k_x64_test_page_site) != 0;
    case CPU_FAULT_DOUBLE: {
      uintptr_t address = (uintptr_t)frame;
      uintptr_t bottom = (uintptr_t)s_double_fault_stack;
      uintptr_t top = bottom + sizeof s_double_fault_stack;
      return (frame->vector == CPU_VECTOR_DOUBLE_FAULT && fault_address == 0 && address >= bottom &&
              address <= top - sizeof *frame) != 0;
    }
    default:
      return false;
  }
}

static bool memory_fault_is_expected(const X64ExceptionFrame* frame, uint64_t fault_address) {
  if (frame->vector != CPU_VECTOR_PAGE_FAULT || fault_address != s_test_address) {
    return false;
  }
  switch (s_test) {
    case CPU_FAULT_WRITE_PROTECT:
      return (frame->error == 3 && frame->instruction == (uintptr_t)k_x64_test_write_site) != 0;
    case CPU_FAULT_EXECUTE_PROTECT:
      return (frame->error == 17 && frame->instruction == s_test_address) != 0;
    case CPU_FAULT_UNMAPPED:
      return (frame->error == 0 && frame->instruction == (uintptr_t)k_x64_test_read_site) != 0;
    default:
      return false;
  }
}
