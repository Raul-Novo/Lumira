; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN x64_irq_timer_dispatch:PROC, x64_irq_ipi_dispatch:PROC, x64_irq_tlb_dispatch:PROC
EXTERN x64_irq_wake_dispatch:PROC
EXTERN x64_breakpoint_dispatch:PROC
EXTERN x64_native_call_dispatch:PROC
EXTERN x64_irq_ps2_keyboard_dispatch:PROC, x64_irq_ps2_mouse_dispatch:PROC
PUBLIC x64_irq_timer_entry, x64_irq_ipi_entry, x64_irq_tlb_entry, x64_irq_spurious_entry
PUBLIC x64_irq_wake_entry, x64_native_call_entry
PUBLIC x64_irq_ps2_keyboard_entry, x64_irq_ps2_mouse_entry
PUBLIC x64_legacy_state_supported, x64_irq_probe_once
PUBLIC x64_breakpoint_entry, x64_breakpoint_probe_once, k_x64_breakpoint_probe_resume

IRQ_SHADOW EQU 20h
IRQ_FXSAVE_BYTES EQU 200h
IRQ_STACK EQU IRQ_SHADOW + IRQ_FXSAVE_BYTES
SAVED_VOLATILES EQU 7 * 8
SAVED_RDX_OFFSET EQU 4 * 8
TRAP_PREFIX EQU 2 * 8
PROBE_SAVE_OFFSET EQU 10h
PROBE_STACK EQU PROBE_SAVE_OFFSET + IRQ_FXSAVE_BYTES + 8

_CONST SEGMENT READ ALIAS(".rdata")
ALIGN 4
k_irq_mxcsr DWORD 01f80h
k_probe_mxcsr DWORD 03f80h
k_probe_fcw WORD 077fh
_CONST ENDS

_TEXT SEGMENT

; The CPU aligns the pre-frame RSP to 16, then pushes five qwords. Save the
; volatile GPRs before making a Microsoft ABI call. Nonvolatile GPRs are
; preserved by the callee. Keep the shadow space separate from FXSAVE64 state.
; The returning trap variant prefixes the hardware frame with a vector and
; a synthetic zero error code. Its frame stays on the interrupted stack.
RETURN_ENTRY MACRO entry, dispatch, trap_vector, timer_frame, native_registers
entry PROC FRAME
  .pushframe
  IFNB <trap_vector>
    push 0
    .allocstack 8
    push trap_vector
    .allocstack 8
  ENDIF
  push rax
  .allocstack 8
  push rcx
  .allocstack 8
  push rdx
  .allocstack 8
  push r8
  .allocstack 8
  push r9
  .allocstack 8
  push r10
  .allocstack 8
  push r11
  .allocstack 8
  sub rsp, IRQ_STACK
  .allocstack IRQ_STACK
  .endprolog
  fxsave64 [rsp + IRQ_SHADOW]
  fninit
  ldmxcsr k_irq_mxcsr
  cld
  IFNB <trap_vector>
    lea rcx, [rsp + IRQ_STACK + SAVED_VOLATILES]
  ELSEIFNB <timer_frame>
    lea rcx, [rsp + IRQ_STACK + SAVED_VOLATILES]
  ENDIF
  IFNB <native_registers>
    ; The service reads RAX, RCX and RDX, then returns results in RAX and RDX.
    lea rdx, [rsp + IRQ_STACK + SAVED_RDX_OFFSET]
  ENDIF
  call dispatch
  fxrstor64 [rsp + IRQ_SHADOW]
  add rsp, IRQ_STACK
  pop r11
  pop r10
  pop r9
  pop r8
  pop rdx
  pop rcx
  pop rax
  IFNB <trap_vector>
    add rsp, TRAP_PREFIX
  ENDIF
  iretq
entry ENDP
ENDM

; Both legacy device vectors use the same saved-state and IRETQ contract.
; The driver drains the matching 8042 byte before the core acknowledges EOI.
RETURN_ENTRY x64_irq_ps2_keyboard_entry, x64_irq_ps2_keyboard_dispatch
RETURN_ENTRY x64_irq_ps2_mouse_entry, x64_irq_ps2_mouse_dispatch
RETURN_ENTRY x64_irq_timer_entry, x64_irq_timer_dispatch,, 1
RETURN_ENTRY x64_irq_ipi_entry, x64_irq_ipi_dispatch
; Shootdown has its own vector so a probe cannot complete a pending request.
RETURN_ENTRY x64_irq_tlb_entry, x64_irq_tlb_dispatch
; Complete EOI and restore the interrupted context before dispatching work.
RETURN_ENTRY x64_irq_wake_entry, x64_irq_wake_dispatch
; A synchronous breakpoint does not acknowledge the APIC.
RETURN_ENTRY x64_breakpoint_entry, x64_breakpoint_dispatch, 3
; DPL 3 is granted only while a native process owns BSP RSP0.
RETURN_ENTRY x64_native_call_entry, x64_native_call_dispatch, 80h,, 1

; A hardware spurious APIC interrupt has no in-service bit and needs no EOI.
x64_irq_spurious_entry PROC FRAME
  .pushframe
  .endprolog
  iretq
x64_irq_spurious_entry ENDP

; IF/DF clear, CR0.EM/TS clear and CR4.OSFXSR set. Reject OSXSAVE, CET and AMD
; fast FXSAVE. Both IRQ and cooperative frames assume the same legacy state.
x64_legacy_state_supported PROC FRAME
  pushfq
  .allocstack 8
  .endprolog
  test DWORD PTR [rsp], 600h
  jnz state_unsupported
  mov rdx, cr0
  test edx, 0ch
  jnz state_unsupported
  mov rdx, cr4
  and edx, 840200h
  cmp edx, 200h
  jne state_unsupported
  mov ecx, 0c0000080h       ; EFER.FFXSR, when present.
  rdmsr
  test eax, 4000h
  jnz state_unsupported
  mov eax, 1
  add rsp, 8
  ret
state_unsupported:
  xor eax, eax
  add rsp, 8
  ret
x64_legacy_state_supported ENDP

; Verify the machine state restored by a real IRQ or a synchronous #BP.
; The helper owns an aligned FXSAVE image of the caller and leaves IF clear.
PROBE_RETURN MACRO entry, is_breakpoint
LOCAL failed, done
entry PROC FRAME
  push rbx
  .pushreg rbx
  push r12
  .pushreg r12
  sub rsp, PROBE_STACK
  .allocstack PROBE_STACK
  .endprolog
  mov r12, rsp
  fxsave64 [rsp + PROBE_SAVE_OFFSET]
  fninit
  fldcw k_probe_fcw
  fld1
  ldmxcsr k_probe_mxcsr
  mov eax, 11h
  mov ecx, 22h
  mov edx, 33h
  mov r8d, 44h
  mov r9d, 55h
  mov r10d, 66h
  mov r11d, 77h
  movq xmm0, rax
  pcmpeqd xmm5, xmm5
  std
  stc
  sti                      ; Maskable interrupts are deferred for one instruction.
  IF is_breakpoint
    int 3
k_x64_breakpoint_probe_resume LABEL BYTE
  ELSE
    hlt                    ; Only a live interrupt resumes this probe.
  ENDIF
  pushfq                   ; Capture IF, DF and CF restored by IRETQ.
  cli
  pop rbx
  cld
  cmp rsp, r12
  jne failed
  and ebx, 601h
  cmp ebx, 601h
  jne failed
  cmp rax, 11h
  jne failed
  cmp rcx, 22h
  jne failed
  cmp rdx, 33h
  jne failed
  cmp r8, 44h
  jne failed
  cmp r9, 55h
  jne failed
  cmp r10, 66h
  jne failed
  cmp r11, 77h
  jne failed
  movq rax, xmm0
  cmp rax, 11h
  jne failed
  pmovmskb eax, xmm5
  cmp eax, 0ffffh
  jne failed
  stmxcsr [rsp]
  cmp DWORD PTR [rsp], 03f80h
  jne failed
  fnstcw [rsp + 4]
  cmp WORD PTR [rsp + 4], 077fh
  jne failed
  fstp QWORD PTR [rsp + 8]  ; The saved x87 stack must still contain 1.0.
  mov rax, 3ff0000000000000h
  cmp QWORD PTR [rsp + 8], rax
  jne failed
  IF is_breakpoint
    mov rax, r12           ; Compare with the RSP observed by the callback.
  ELSE
    mov eax, 1
  ENDIF
  jmp done
failed:
  xor eax, eax
done:
  fxrstor64 [rsp + PROBE_SAVE_OFFSET]
  add rsp, PROBE_STACK
  pop r12
  pop rbx
  ret
entry ENDP
ENDM

PROBE_RETURN x64_irq_probe_once, 0
PROBE_RETURN x64_breakpoint_probe_once, 1
_TEXT ENDS
END
