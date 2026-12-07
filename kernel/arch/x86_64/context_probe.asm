; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN scheduler_yield:PROC
EXTERN cpu_irq_save:PROC, cpu_irq_restore:PROC, cpu_irq_enabled:PROC
PUBLIC x64_context_probe, x64_irq_mask_probe

PROBE_XMM6 EQU 20h
PROBE_XMM15 EQU 30h
PROBE_MXCSR EQU 40h
PROBE_EXPECTED_MXCSR EQU 44h
PROBE_SAMPLE EQU 48h
PROBE_FCW EQU 4ch
PROBE_EXPECTED_FCW EQU 4eh
PROBE_SEED EQU 50h
PROBE_RESERVE EQU 58h
IRQ_IF EQU 200h

_TEXT SEGMENT

; Expect all nonvolatile integer registers to be distinct functions of the
; thread's seed, so swapping state between two saved stacks is observable.
EXPECT_GPR MACRO reg, delta
  lea rax, [rdx + delta]
  cmp reg, rax
  jne probe_failed
ENDM

; Diagnostic on QEMU after the APIC test has stopped its timer. RCX is the
; scheduler, RDX our pattern. An odd seed enters yield with IF=1. Preserve the
; ordinary caller's registers and FP controls while testing the suspension.
x64_context_probe PROC FRAME
  push rbx
  .pushreg rbx
  push rbp
  .pushreg rbp
  push rsi
  .pushreg rsi
  push rdi
  .pushreg rdi
  push r12
  .pushreg r12
  push r13
  .pushreg r13
  push r14
  .pushreg r14
  push r15
  .pushreg r15
  sub rsp, PROBE_RESERVE
  .allocstack PROBE_RESERVE
  movaps XMMWORD PTR [rsp + PROBE_XMM6], xmm6
  .savexmm128 xmm6, PROBE_XMM6
  movaps XMMWORD PTR [rsp + PROBE_XMM15], xmm15
  .savexmm128 xmm15, PROBE_XMM15
  .endprolog

  mov QWORD PTR [rsp + PROBE_SEED], rdx
  stmxcsr [rsp + PROBE_MXCSR]
  fnstcw WORD PTR [rsp + PROBE_FCW]
  mov eax, edx
  and eax, 1
  shl eax, 13
  or eax, 01f80h
  mov DWORD PTR [rsp + PROBE_EXPECTED_MXCSR], eax
  ldmxcsr [rsp + PROBE_EXPECTED_MXCSR]
  mov eax, edx
  and eax, 1
  shl eax, 10
  or eax, 037fh
  mov WORD PTR [rsp + PROBE_EXPECTED_FCW], ax
  fldcw WORD PTR [rsp + PROBE_EXPECTED_FCW]

  lea rbx, [rdx + 11h]
  lea rbp, [rdx + 22h]
  lea rsi, [rdx + 33h]
  lea rdi, [rdx + 44h]
  lea r12, [rdx + 55h]
  lea r13, [rdx + 66h]
  lea r14, [rdx + 77h]
  lea r15, [rdx + 88h]
  movq xmm6, rdx
  punpcklqdq xmm6, xmm6
  mov rax, rdx
  not rax
  movq xmm15, rax
  punpcklqdq xmm15, xmm15
  test edx, 1
  jz probe_yield
  sti
probe_yield:
  call scheduler_yield
  pushfq                    ; Capture restored IF before disabling delivery.
  cli
  pop r8
  test eax, eax             ; SCHEDULER_OK is zero.
  jne probe_failed
  mov rdx, QWORD PTR [rsp + PROBE_SEED]
  mov ecx, edx
  and ecx, 1
  shl ecx, 9
  and r8d, IRQ_IF
  cmp r8d, ecx
  jne probe_failed
  EXPECT_GPR rbx, 11h
  EXPECT_GPR rbp, 22h
  EXPECT_GPR rsi, 33h
  EXPECT_GPR rdi, 44h
  EXPECT_GPR r12, 55h
  EXPECT_GPR r13, 66h
  EXPECT_GPR r14, 77h
  EXPECT_GPR r15, 88h

  movq xmm0, rdx
  punpcklqdq xmm0, xmm0
  pcmpeqb xmm0, xmm6
  pmovmskb eax, xmm0
  cmp eax, 0ffffh
  jne probe_failed
  not rdx
  movq xmm0, rdx
  punpcklqdq xmm0, xmm0
  pcmpeqb xmm0, xmm15
  pmovmskb eax, xmm0
  cmp eax, 0ffffh
  jne probe_failed
  stmxcsr [rsp + PROBE_SAMPLE]
  mov eax, DWORD PTR [rsp + PROBE_SAMPLE]
  cmp eax, DWORD PTR [rsp + PROBE_EXPECTED_MXCSR]
  jne probe_failed
  fnstcw WORD PTR [rsp + PROBE_SAMPLE]
  mov ax, WORD PTR [rsp + PROBE_SAMPLE]
  cmp ax, WORD PTR [rsp + PROBE_EXPECTED_FCW]
  jne probe_failed
  mov eax, 1
  jmp probe_done
probe_failed:
  xor eax, eax
probe_done:
  ldmxcsr [rsp + PROBE_MXCSR]
  fldcw WORD PTR [rsp + PROBE_FCW]
  movaps xmm6, XMMWORD PTR [rsp + PROBE_XMM6]
  movaps xmm15, XMMWORD PTR [rsp + PROBE_XMM15]
  add rsp, PROBE_RESERVE
  pop r15
  pop r14
  pop r13
  pop r12
  pop rdi
  pop rsi
  pop rbp
  pop rbx
  ret
x64_context_probe ENDP

; Both incoming and outgoing IF are clear. In between, verify that an inner
; save observes IF=0, its restore leaves delivery disabled, and the outer
; restore reinstates the IF=1 that was present before the first save.
x64_irq_mask_probe PROC FRAME
  sub rsp, 28h
  .allocstack 28h
  .endprolog
  sti
  call cpu_irq_save
  mov QWORD PTR [rsp + 20h], rax
  cmp rax, IRQ_IF
  jne mask_failed
  call cpu_irq_save
  test rax, rax
  jne mask_failed
  mov rcx, rax
  call cpu_irq_restore
  call cpu_irq_enabled
  test al, al
  jne mask_failed
  mov rcx, QWORD PTR [rsp + 20h]
  call cpu_irq_restore
  pushfq
  cli
  pop rdx
  xor eax, eax
  test edx, IRQ_IF
  setnz al
  add rsp, 28h
  ret
mask_failed:
  cli
  xor eax, eax
  add rsp, 28h
  ret
x64_irq_mask_probe ENDP

_TEXT ENDS
END
