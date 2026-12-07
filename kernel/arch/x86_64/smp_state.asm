; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC x64_ap_load_state, x64_ap_store_state, x64_cpu_relax

_TEXT SEGMENT

; An aligned WB load has acquire ordering on x86-64.
x64_ap_load_state PROC
  mov eax, DWORD PTR [rcx]
  ret
x64_ap_load_state ENDP

; Locked exchange publishes mailbox commands and results before peers
; observe the new state. It also orders earlier page-table writes.
x64_ap_store_state PROC
  xchg DWORD PTR [rcx], edx
  ret
x64_ap_store_state ENDP

; Hint while the BSP polls the AP mailbox with interrupts masked.
x64_cpu_relax PROC
  pause
  ret
x64_cpu_relax ENDP

_TEXT ENDS
END
