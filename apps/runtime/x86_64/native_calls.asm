; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE

PUBLIC lumira_native_call, lumira_native_wait_event
PUBLIC lumira_native_send_message, lumira_native_receive_message
PUBLIC lumira_native_send_buffer, lumira_native_receive_buffer
PUBLIC lumira_native_create_channel
PUBLIC lumira_native_transfer_endpoint, lumira_native_accept_endpoint

.code
; Only the user wrapper dereferences the optional output pointer.
RETURN_VALUE MACRO
LOCAL done
    test r8, r8
    jz done
    mov QWORD PTR [r8], rdx
done:
    ret
ENDM

lumira_native_call PROC
    ; Marshal Microsoft x64 inputs to the native gate. R8 stays in Ring 3.
    mov rax, rcx
    mov rcx, rdx
    xor edx, edx            ; No second operand in the one-argument wrapper.
    int 80h
    RETURN_VALUE
lumira_native_call ENDP

lumira_native_wait_event PROC
    ; Microsoft x64 already puts the handle in RCX and duration in RDX.
    mov eax, 9              ; LUMIRA_NATIVE_WAIT_EVENT.
    int 80h
    ret
lumira_native_wait_event ENDP

lumira_native_send_message PROC
    ; RCX is the endpoint handle, RDX is the complete 64-bit message.
    mov eax, 11             ; LUMIRA_NATIVE_SEND_MESSAGE.
    int 80h
    ret
lumira_native_send_message ENDP

lumira_native_receive_message PROC
    ; RCX is the endpoint handle, RDX is the relative timeout.
    mov eax, 12             ; LUMIRA_NATIVE_RECEIVE_MESSAGE.
    int 80h
    RETURN_VALUE
lumira_native_receive_message ENDP

lumira_native_send_buffer PROC
    ; RCX is the endpoint handle, RDX addresses the caller's descriptor.
    mov eax, 13             ; LUMIRA_NATIVE_SEND_BUFFER.
    int 80h
    ret
lumira_native_send_buffer ENDP

lumira_native_receive_buffer PROC
    ; RDX points to the descriptor on entry and carries the byte count back.
    ; R8 is the optional result pointer and stays in the user stub.
    mov eax, 14             ; LUMIRA_NATIVE_RECEIVE_BUFFER.
    int 80h
    RETURN_VALUE
lumira_native_receive_buffer ENDP

lumira_native_create_channel PROC
    ; RCX is the user address of LumiraNativeChannel. The kernel copies both
    ; handles before returning. RDX is reserved and must be zero.
    mov eax, 15             ; LUMIRA_NATIVE_CREATE_CHANNEL.
    xor edx, edx
    int 80h
    ret
lumira_native_create_channel ENDP

lumira_native_transfer_endpoint PROC
    ; RCX is the recipient permit, RDX the handle surrendered on success.
    mov eax, 16             ; LUMIRA_NATIVE_TRANSFER_ENDPOINT.
    int 80h
    ret
lumira_native_transfer_endpoint ENDP

lumira_native_accept_endpoint PROC
    ; RCX is the relative timeout. Only the Ring 3 stub writes the optional
    ; handle output. The native operation requires RDX to be zero on entry.
    mov r8, rdx
    xor edx, edx
    mov eax, 17             ; LUMIRA_NATIVE_ACCEPT_ENDPOINT.
    int 80h
    RETURN_VALUE
lumira_native_accept_endpoint ENDP
END
