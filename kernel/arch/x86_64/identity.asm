; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC cpu_brand
_TEXT SEGMENT

; Microsoft x64: RCX is the caller's 49-byte buffer. CPUID clobbers RBX,
; so the prologue preserves it and describes the saved slot for unwind.
cpu_brand PROC FRAME
  push rbx
  .pushreg rbx
  .endprolog
  test rcx, rcx
  jz brand_unavailable
  mov r8, rcx
  mov eax, 80000000h
  cpuid
  cmp eax, 80000004h
  jb brand_unavailable

  ; Each of these three leaves contributes 16 ASCII bytes in register order.
  mov r9d, 80000002h
brand_leaf:
  mov eax, r9d
  cpuid
  mov DWORD PTR [r8], eax
  mov DWORD PTR [r8 + 4], ebx
  mov DWORD PTR [r8 + 8], ecx
  mov DWORD PTR [r8 + 12], edx
  add r8, 16
  inc r9d
  cmp r9d, 80000004h
  jbe brand_leaf
  mov BYTE PTR [r8], 0
  mov eax, 1
  pop rbx
  ret
brand_unavailable:
  xor eax, eax
  pop rbx
  ret
cpu_brand ENDP

_TEXT ENDS
END
