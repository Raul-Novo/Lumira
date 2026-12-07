; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN x64_exception_dispatch:PROC
PUBLIC k_x64_vector_entries

; Long-mode hardware aligns RSP to 16 and pushes SS,RSP,RFLAGS,CS,RIP plus
; an error code for the specified exceptions. Each stub normalizes that frame.
; Fatal only: no IRET, no promise to preserve GPR/SIMD state for resumption.
; .pushframe describes the hardware frame; .allocstack describes our pushes.
X64_VECTOR MACRO vector
x64_vector_&vector PROC FRAME
  IF (vector EQ 8) OR (vector EQ 10) OR (vector EQ 11) OR (vector EQ 12) OR (vector EQ 13) OR (vector EQ 14) OR (vector EQ 17) OR (vector EQ 21) OR (vector EQ 29) OR (vector EQ 30)
    .pushframe CODE
  ELSE
    .pushframe
    push 0
    .allocstack 8
  ENDIF
  push vector
  .allocstack 8
  sub rsp, 28h
  .allocstack 28h
  .endprolog
  cld
  lea rcx, [rsp + 28h]
  mov rdx, cr2
  mov r8, rax              ; Only the user completion gate consumes RAX.
  call x64_exception_dispatch
x64_terminal_&vector:
  cli
  hlt
  jmp x64_terminal_&vector
x64_vector_&vector ENDP
ENDM

_TEXT SEGMENT
vector_number = 0
REPT 256
  X64_VECTOR %vector_number
  vector_number = vector_number + 1
ENDM
_TEXT ENDS

X64_VECTOR_ADDRESS MACRO vector
  DQ x64_vector_&vector
ENDM

_CONST SEGMENT READ ALIAS(".rdata")
ALIGN 8
k_x64_vector_entries LABEL QWORD
vector_number = 0
REPT 256
  X64_VECTOR_ADDRESS %vector_number
  vector_number = vector_number + 1
ENDM
_CONST ENDS
END
