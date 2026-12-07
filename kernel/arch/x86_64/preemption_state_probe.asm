; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC x64_preemption_probe

PROBE_XMM15 EQU 20h
PROBE_MXCSR EQU 30h
PROBE_FCW EQU 34h
PROBE_RELEASE EQU 38h
PROBE_SEED EQU 40h
PROBE_EXPECTED_MXCSR EQU 48h
PROBE_EXPECTED_FCW EQU 4ch
PROBE_SAMPLE EQU 50h
PROBE_RESERVE EQU 58h
PROBE_RFLAGS EQU 601h        ; IF, DF and CF must all survive the spin.

_TEXT SEGMENT

EXPECT_REGISTER MACRO reg, delta
  mov rcx, QWORD PTR [rsp + PROBE_SEED]
  lea rcx, [rcx + delta]
  cmp reg, rcx
  jne preemption_failed
ENDM

; Microsoft x64: RCX = arrived, RDX = release, R8 = seed. Keep GPRs, SIMD,
; x87 and flags live while the other worker and the BSP run. This routine
; never calls or halts. Only an interrupt can switch away from the poll loop.
x64_preemption_probe PROC FRAME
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
  movaps XMMWORD PTR [rsp + PROBE_XMM15], xmm15
  .savexmm128 xmm15, PROBE_XMM15
  .endprolog

  mov QWORD PTR [rsp + PROBE_RELEASE], rdx
  mov QWORD PTR [rsp + PROBE_SEED], r8
  stmxcsr [rsp + PROBE_MXCSR]
  fnstcw WORD PTR [rsp + PROBE_FCW]
  mov eax, r8d
  and eax, 1
  shl eax, 13
  or eax, 01f80h
  mov DWORD PTR [rsp + PROBE_EXPECTED_MXCSR], eax
  ldmxcsr [rsp + PROBE_EXPECTED_MXCSR]
  mov eax, r8d
  and eax, 1
  shl eax, 10
  or eax, 037fh
  mov WORD PTR [rsp + PROBE_EXPECTED_FCW], ax
  fldcw WORD PTR [rsp + PROBE_EXPECTED_FCW]
  fild QWORD PTR [rsp + PROBE_SEED]
  movq xmm0, r8
  punpcklqdq xmm0, xmm0
  mov rax, r8
  not rax
  movq xmm15, rax
  punpcklqdq xmm15, xmm15

  mov r12, rsp
  mov r13, rdx
  lea rax, [r8 + 11h]
  lea rbx, [r8 + 22h]
  lea rbp, [r8 + 33h]
  lea rsi, [r8 + 44h]
  lea rdi, [r8 + 55h]
  lea rdx, [r8 + 66h]
  lea r9, [r8 + 77h]
  lea r10, [r8 + 88h]
  lea r11, [r8 + 99h]
  lea r14, [r8 + 0aah]
  lea r15, [r8 + 0bbh]
  lea r8, [r8 + 0cch]
  std
  stc
  mov DWORD PTR [rcx], 1
preemption_poll:
  pause
  mov ecx, DWORD PTR [r13]
  jrcxz preemption_poll     ; Keep flags live across every interrupt in the loop.

  mov DWORD PTR [rsp + PROBE_SAMPLE], ecx
  pushfq
  pop rcx
  cld                       ; All paths to the Microsoft ABI return have DF=0.
  and ecx, PROBE_RFLAGS
  cmp ecx, PROBE_RFLAGS
  jne preemption_failed
  cmp DWORD PTR [rsp + PROBE_SAMPLE], 1
  jne preemption_failed
  cmp rsp, r12
  jne preemption_failed
  cmp r13, QWORD PTR [rsp + PROBE_RELEASE]
  jne preemption_failed
  cmp DWORD PTR [r13], 1
  jne preemption_failed
  EXPECT_REGISTER rax, 11h
  EXPECT_REGISTER rbx, 22h
  EXPECT_REGISTER rbp, 33h
  EXPECT_REGISTER rsi, 44h
  EXPECT_REGISTER rdi, 55h
  EXPECT_REGISTER rdx, 66h
  EXPECT_REGISTER r9, 77h
  EXPECT_REGISTER r10, 88h
  EXPECT_REGISTER r11, 99h
  EXPECT_REGISTER r14, 0aah
  EXPECT_REGISTER r15, 0bbh
  EXPECT_REGISTER r8, 0cch

  mov rcx, QWORD PTR [rsp + PROBE_SEED]
  fistp QWORD PTR [rsp + PROBE_SAMPLE]
  cmp rcx, QWORD PTR [rsp + PROBE_SAMPLE]
  jne preemption_failed
  movq xmm1, rcx
  punpcklqdq xmm1, xmm1
  pcmpeqb xmm1, xmm0
  pmovmskb ecx, xmm1
  cmp ecx, 0ffffh
  jne preemption_failed
  mov rcx, QWORD PTR [rsp + PROBE_SEED]
  not rcx
  movq xmm1, rcx
  punpcklqdq xmm1, xmm1
  pcmpeqb xmm1, xmm15
  pmovmskb ecx, xmm1
  cmp ecx, 0ffffh
  jne preemption_failed
  stmxcsr [rsp + PROBE_SAMPLE]
  mov ecx, DWORD PTR [rsp + PROBE_SAMPLE]
  cmp ecx, DWORD PTR [rsp + PROBE_EXPECTED_MXCSR]
  jne preemption_failed
  fnstcw WORD PTR [rsp + PROBE_SAMPLE]
  mov cx, WORD PTR [rsp + PROBE_SAMPLE]
  cmp cx, WORD PTR [rsp + PROBE_EXPECTED_FCW]
  jne preemption_failed
  mov eax, 1
  jmp preemption_done

preemption_failed:
  xor eax, eax
preemption_done:
  fninit
  fldcw WORD PTR [rsp + PROBE_FCW]
  ldmxcsr [rsp + PROBE_MXCSR]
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
x64_preemption_probe ENDP

_TEXT ENDS
END
