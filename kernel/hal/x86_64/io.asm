; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC hal_port_read8, hal_port_write8, hal_port_write32, hal_halt
_TEXT SEGMENT

; Leaf functions, Microsoft x64 ABI. Preserve all nonvolatile registers.
; RCX: port. RDX: output value when present. Ring 0, x86-64 baseline.
hal_port_read8 PROC
  mov dx, cx
  xor eax, eax
  in al, dx
  ret
hal_port_read8 ENDP

hal_port_write8 PROC
  mov eax, edx
  mov dx, cx
  out dx, al
  ret
hal_port_write8 ENDP

hal_port_write32 PROC
  mov eax, edx
  mov dx, cx
  out dx, eax
  ret
hal_port_write32 ENDP

; Terminal state; no return. NMI may wake HLT, so repeat with IF cleared.
hal_halt PROC
  cli
halt_again:
  hlt
  jmp halt_again
hal_halt ENDP
_TEXT ENDS
END
