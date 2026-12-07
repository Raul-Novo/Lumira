; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
; Host tests use identical instructions with private names to avoid CRT collisions.
IFDEF LUMIRA_RUNTIME_TEST
memcpy TEXTEQU <test_memcpy>
memset TEXTEQU <test_memset>
ENDIF
PUBLIC memcpy, memset
_TEXT SEGMENT
; Compiler support only, Microsoft x64 ABI, leaf, no nonvolatile clobbers.
; RCX: valid destination, RDX: disjoint source/value, R8: byte count.
; Caller validates ranges. No hosted CRT, no allocation, zero length is valid.
memcpy PROC
  mov rax, rcx
  test r8, r8
  jz copy_done
copy_next:
  mov r9b, BYTE PTR [rdx]
  mov BYTE PTR [rcx], r9b
  inc rdx
  inc rcx
  dec r8
  jnz copy_next
copy_done:
  ret
memcpy ENDP

memset PROC
  mov rax, rcx
  test r8, r8
  jz set_done
set_next:
  mov BYTE PTR [rcx], dl
  inc rcx
  dec r8
  jnz set_next
set_done:
  ret
memset ENDP
_TEXT ENDS
END
