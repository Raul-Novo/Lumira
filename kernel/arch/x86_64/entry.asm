; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN kernel_main:PROC
PUBLIC lumira_entry
PUBLIC x64_boot_stack_top
PUBLIC x64_initialize_legacy

_DATA SEGMENT
ALIGN 16
boot_stack BYTE 65536 DUP (0)
x64_boot_stack_top LABEL BYTE
initial_mxcsr DWORD 01f80h
_DATA ENDS

_TEXT SEGMENT
; Limine System V handoff, no arguments, no return address contract.
; Deliberate unwind boundary: there is no caller to unwind into.
; Replaces RSP, initializes x87/SSE2 for MSVC-generated code, clears DF.
; All incoming registers are disposable. IF stays clear throughout boot.
lumira_entry PROC
  cli
  cld
  lea rsp, x64_boot_stack_top
  xor ebp, ebp
  sub rsp, 20h  ; 16-byte alignment and 32-byte Microsoft shadow space.
  call x64_initialize_legacy
  call kernel_main
entry_halt:
  cli
  hlt
  jmp entry_halt
lumira_entry ENDP

; BSP and AP use the same freestanding legacy FP/SSE setup before entering C.
; Microsoft x64 leaf. Clobbers RAX and FP state, preserving the AP argument.
x64_initialize_legacy PROC
  mov rax, cr0
  and rax, NOT 0ch  ; Clear EM and TS.
  or rax, 22h  ; MP and NE.
  mov cr0, rax
  mov rax, cr4
  or rax, 600h  ; OSFXSR and OSXMMEXCPT.
  mov cr4, rax
  fninit
  ldmxcsr initial_mxcsr
  ret
x64_initialize_legacy ENDP
_TEXT ENDS
END
