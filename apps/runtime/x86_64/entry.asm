; SPDX-License-Identifier: MIT
option casemap:none

EXTERN lumira_app_main:PROC, lumira_native_call:PROC
PUBLIC lumira_user_start

.code
lumira_user_start PROC
    ; The scheduler provides an aligned stack with no return address.
    ; RCX carries the launch argument. Reserve x64 home space for C.
    sub rsp, 20h
    call lumira_app_main
    mov rdx, rax
    mov ecx, 2              ; LUMIRA_NATIVE_EXIT takes the application's exit code.
    xor r8d, r8d
    call lumira_native_call
    ud2                     ; A successful exit cannot resume this process.
lumira_user_start ENDP
END
