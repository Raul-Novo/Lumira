; SPDX-License-Identifier: MIT
option casemap:none

EXTERN native_probe_main:PROC, lumira_native_call:PROC
PUBLIC lumira_user_start, native_probe_gate_state, native_probe_wait_state

.code
lumira_user_start PROC
    ; The scheduler starts without a caller, with RSP aligned to 16 bytes
    ; and RCX holding the launch argument. Home space precedes the C call.
    sub rsp, 20h
    call native_probe_main
    cmp rax, 4c554446h       ; NATIVE_PROBE_TOUCH_GUARD from native_probe_main.
    je touch_guard
    cmp rax, 4c554447h       ; NATIVE_PROBE_TOUCH_LEGACY from native_probe_main.
    je touch_legacy
    mov rdx, rax
    mov ecx, 2              ; LUMIRA_NATIVE_EXIT.
    xor r8d, r8d
    call lumira_native_call
    ud2                     ; A successful exit has no user continuation.
touch_guard:
    ; The file reserves 64 KiB. RSP is already 32 bytes below its initial
    ; top, so this read must hit the unmapped guard below the user stack.
    mov eax, DWORD PTR [rsp - 10000h]
    ud2                     ; Different vector if the guard was mapped.
touch_legacy:
    ; Diagnostic gate 7Fh is private to the kernel's synthetic userspace.
    int 7fh
    ud2
lumira_user_start ENDP

; Verify the raw ABI at CPL 3. Restore the caller's x87/SSE state and
; return with DF clear as required by the Microsoft x64 ABI.
PROBE_GATE MACRO probe, waiting
LOCAL failed, restore
probe PROC FRAME
    push rbx
    .pushreg rbx
    sub rsp, 220h
    .allocstack 220h
    .endprolog
    fxsave64 [rsp]
    fninit
    fld1
    mov DWORD PTR [rsp + 200h], 3f80h
    ldmxcsr DWORD PTR [rsp + 200h]
    IF waiting
      mov eax, 9            ; WAIT_EVENT: RCX=handle, RDX=duration.
      mov QWORD PTR [rsp + 210h], 0
    ELSE
      mov QWORD PTR [rsp + 210h], rcx  ; Expected ABI version.
      xor eax, eax          ; LUMIRA_NATIVE_QUERY_VERSION.
      xor ecx, ecx
      mov edx, 22h
    ENDIF
    mov QWORD PTR [rsp + 218h], rcx
    mov ebx, 33h
    mov r8d, 44h
    mov r9d, 55h
    mov r10d, 66h
    mov r11d, 77h
    movq xmm0, rbx
    pcmpeqd xmm5, xmm5
    std
    stc
    int 80h
    pushfq                  ; Capture IF, DF and CF before modifying flags.
    pop QWORD PTR [rsp + 208h]
    cld
    IF waiting
      cmp rax, 7            ; LUMIRA_NATIVE_TIMED_OUT after a real wait.
    ELSE
      cmp rax, 0
    ENDIF
    jne failed
    cmp rdx, QWORD PTR [rsp + 210h]
    jne failed
    cmp rcx, QWORD PTR [rsp + 218h]
    jne failed
    cmp rbx, 33h
    jne failed
    cmp r8, 44h
    jne failed
    cmp r9, 55h
    jne failed
    cmp r10, 66h
    jne failed
    cmp r11, 77h
    jne failed
    mov eax, DWORD PTR [rsp + 208h]
    and eax, 601h
    cmp eax, 601h
    jne failed
    movq rax, xmm0
    cmp rax, 33h
    jne failed
    pmovmskb eax, xmm5
    cmp eax, 0ffffh
    jne failed
    stmxcsr DWORD PTR [rsp + 200h]
    cmp DWORD PTR [rsp + 200h], 3f80h
    jne failed
    fstp QWORD PTR [rsp + 208h]
    mov rax, 3ff0000000000000h
    cmp QWORD PTR [rsp + 208h], rax
    jne failed
    mov eax, 1
    jmp restore
failed:
    xor eax, eax
restore:
    fxrstor64 [rsp]
    add rsp, 220h
    pop rbx
    ret
probe ENDP
ENDM

PROBE_GATE native_probe_gate_state, 0
PROBE_GATE native_probe_wait_state, 1
END
