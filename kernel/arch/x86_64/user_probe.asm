; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC x64_user_enter, x64_user_leave, x64_user_swap
PUBLIC k_x64_user_probe_start, k_x64_user_probe_end
PUBLIC k_x64_user_signal, k_x64_user_signal_resume
PUBLIC k_x64_user_read, k_x64_user_write, k_x64_user_execute, k_x64_user_io
PUBLIC k_x64_user_worker, k_x64_user_worker_exit

USER_DATA EQU 2bh
USER_CODE EQU 33h
KERNEL_DATA EQU 10h
USER_PROBE_VECTOR EQU 7fh
IA32_FS_BASE EQU 0c0000100h
IA32_GS_BASE EQU 0c0000101h
SAVED_FS_BASE EQU 200h
SAVED_GS_BASE EQU 208h
SAVED_FS EQU 210h
SAVED_GS EQU 212h
SAVED_DS EQU 214h
SAVED_ES EQU 216h
KERNEL_SAVE EQU 218h

SAVE_BASE MACRO segment_reg, msr, base_offset, selector_offset, clear_base
  mov WORD PTR [rsp + selector_offset], segment_reg
  mov ecx, msr
  rdmsr
  mov DWORD PTR [rsp + base_offset], eax
  mov DWORD PTR [rsp + base_offset + 4], edx
  IF clear_base
    xor eax, eax
    xor edx, edx
    mov segment_reg, ax
    wrmsr
  ENDIF
ENDM

RESTORE_BASE MACRO segment_reg, msr, base_offset, selector_offset
  mov segment_reg, WORD PTR [rsp + selector_offset]
  mov ecx, msr
  mov eax, DWORD PTR [rsp + base_offset]
  mov edx, DWORD PTR [rsp + base_offset + 4]
  wrmsr
ENDM

_CONST SEGMENT READ ALIAS(".rdata")
ALIGN 16
; Legacy 512-byte FXSAVE image with reset x87/MXCSR and zero data registers.
k_user_fx LABEL BYTE
  WORD 037fh
  BYTE 22 DUP (0)
  DWORD 01f80h
  BYTE 484 DUP (0)

; Copied to a fresh user RX page. All instructions are position independent.
k_x64_user_probe_start LABEL BYTE
k_x64_user_signal LABEL BYTE
  mov ax, cs
  push rax                 ; Store the observed CPL/selector on the user stack.
  int USER_PROBE_VECTOR
k_x64_user_signal_resume LABEL BYTE
  ud2                      ; A misplaced IRET cannot continue silently.
k_x64_user_read LABEL BYTE
  mov rax, QWORD PTR [rcx]
  ud2
k_x64_user_write LABEL BYTE
  mov BYTE PTR [rcx], 0
  ud2
k_x64_user_execute LABEL BYTE
  jmp rcx
k_x64_user_io LABEL BYTE
  out 80h, al              ; The TSS provides no I/O permissions and IOPL is zero.
  ud2
; RCX is the writable control block. The peer can release this loop only
; after the scheduler has switched away from the user context.
k_x64_user_worker LABEL BYTE
  mov r10d, 0abcd0123h
  mov r12d, 0cafe3291h
  mov r13, rsp
  movq xmm0, r10
  movq xmm15, r12
  fld1
  sub rsp, 10h
  mov DWORD PTR [rsp], 03f80h
  ldmxcsr [rsp]
  std
  mov QWORD PTR [rcx], 1
user_wait_for_peer:
  pause
  cmp QWORD PTR [rcx + 8], 0
  je user_wait_for_peer
  pushfq
  pop rax
  cld
  and eax, 600h
  cmp eax, 600h           ; IF and DF were both preserved through IRETQ.
  jne user_state_failure
  cmp r10d, 0abcd0123h
  jne user_state_failure
  cmp r12d, 0cafe3291h
  jne user_state_failure
  movq rax, xmm0
  cmp rax, r10
  jne user_state_failure
  movq rax, xmm15
  cmp rax, r12
  jne user_state_failure
  stmxcsr [rsp]
  cmp DWORD PTR [rsp], 03f80h
  jne user_state_failure
  fstp QWORD PTR [rsp + 8]
  mov rax, 3ff0000000000000h
  cmp QWORD PTR [rsp + 8], rax
  jne user_state_failure
  add rsp, 10h
  cmp rsp, r13
  jne user_state_failure
  mov eax, 06ch
  int USER_PROBE_VECTOR
k_x64_user_worker_exit LABEL BYTE
user_state_failure:
  ud2
k_x64_user_probe_end LABEL BYTE
_CONST ENDS

_TEXT SEGMENT
; A saved Microsoft x64 continuation includes SIMD and both segment bases.
USER_SAVE_STACK MACRO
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
  sub rsp, KERNEL_SAVE
  .allocstack KERNEL_SAVE
  .endprolog
  fxsave64 [rsp]
  mov WORD PTR [rsp + SAVED_DS], ds
  mov WORD PTR [rsp + SAVED_ES], es
ENDM

; RCX=user RIP, RDX=user RSP, R8=user argument, R9=saved kernel RSP slot.
; The fifth Microsoft x64 argument supplies the initial user RFLAGS.
x64_user_enter PROC FRAME
  USER_SAVE_STACK
  mov QWORD PTR [r9], rsp
  mov r10, rcx
  mov r11, rdx
  SAVE_BASE fs, IA32_FS_BASE, SAVED_FS_BASE, SAVED_FS, 1
  SAVE_BASE gs, IA32_GS_BASE, SAVED_GS_BASE, SAVED_GS, 1
  fxrstor64 k_user_fx
  mov rax, QWORD PTR [rsp + KERNEL_SAVE + 8 * 8 + 28h]
  mov dx, USER_DATA
  mov ds, dx
  mov es, dx
  push USER_DATA
  push r11
  push rax
  push USER_CODE
  push r10
  mov rcx, r8
  xor eax, eax
  xor edx, edx
  xor ebx, ebx
  xor ebp, ebp
  xor esi, esi
  xor edi, edi
  xor r8d, r8d
  xor r9d, r9d
  xor r10d, r10d
  xor r11d, r11d
  xor r12d, r12d
  xor r13d, r13d
  xor r14d, r14d
  xor r15d, r15d
  iretq
x64_user_enter ENDP

; RCX=target saved frame, RDX=outgoing frame slot. Suspending or resuming an
; IRQ uses the same frame. The IRQ stub still owns the interrupted user regs.
x64_user_swap PROC FRAME
  USER_SAVE_STACK
  mov QWORD PTR [rdx], rsp
  mov r10, rcx
  SAVE_BASE fs, IA32_FS_BASE, SAVED_FS_BASE, SAVED_FS, 0
  SAVE_BASE gs, IA32_GS_BASE, SAVED_GS_BASE, SAVED_GS, 0
  mov rcx, r10
  jmp x64_user_leave
x64_user_swap ENDP

; Unwind boundary across stacks. RCX is the destination's saved RSP.
x64_user_leave PROC
  mov rsp, rcx
  RESTORE_BASE fs, IA32_FS_BASE, SAVED_FS_BASE, SAVED_FS
  RESTORE_BASE gs, IA32_GS_BASE, SAVED_GS_BASE, SAVED_GS
  mov ds, WORD PTR [rsp + SAVED_DS]
  mov es, WORD PTR [rsp + SAVED_ES]
  mov ax, KERNEL_DATA
  mov ss, ax
  fxrstor64 [rsp]
  add rsp, KERNEL_SAVE
  pop r15
  pop r14
  pop r13
  pop r12
  pop rdi
  pop rsi
  pop rbp
  pop rbx
  ret
x64_user_leave ENDP
_TEXT ENDS
END
