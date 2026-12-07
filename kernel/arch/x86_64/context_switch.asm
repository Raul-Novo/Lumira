; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN hal_halt:PROC
PUBLIC cpu_context_switch, x64_context_entry

CONTEXT_LEGACY_BYTES EQU 200h
CONTEXT_ALIGNMENT_SLOT EQU 8
CONTEXT_RESERVE EQU CONTEXT_LEGACY_BYTES + CONTEXT_ALIGNMENT_SLOT

_TEXT SEGMENT

; Microsoft x64: RCX points to the outgoing context slot, RDX is a suspended
; RSP whose frame matches context.c. IF=DF=0 and the legacy FP state is enabled.
; The normal CALL already saved RIP. Eight pushes preserve the nonvolatile GPRs
; and leave RSP at 8 mod 16. The extra eight bytes align the FXSAVE64 image.
cpu_context_switch PROC FRAME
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
  sub rsp, CONTEXT_RESERVE
  .allocstack CONTEXT_RESERVE
  .endprolog
  fxsave64 [rsp]
  mov QWORD PTR [rcx], rsp  ; Publish a complete frame before changing stacks.
  mov rsp, rdx             ; No instruction below this point uses the old stack.
  fxrstor64 [rsp]
  add rsp, CONTEXT_RESERVE
  pop r15
  pop r14
  pop r13
  pop r12
  pop rdi
  pop rsi
  pop rbp
  pop rbx
  ret
cpu_context_switch ENDP

; Synthetic first return. RSP is the 16-byte-aligned end of the new stack.
; There is no outer CALL frame to unwind into. Provide shadow space before the
; first ordinary ABI call. R12 is the entry, R13 the borrowed argument.
x64_context_entry PROC
  sub rsp, 20h
  mov rcx, r13
  call r12
  call hal_halt             ; The scheduler's entry wrapper must not return.
x64_context_entry ENDP

_TEXT ENDS
END
