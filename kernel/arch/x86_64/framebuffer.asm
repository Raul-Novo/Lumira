; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC x64_framebuffer_flush

_TEXT SEGMENT

; Microsoft x64 leaf. Drain this CPU's write-combining stores before
; reporting presentation. No registers or stack slots are modified.
x64_framebuffer_flush PROC
  sfence
  ret
x64_framebuffer_flush ENDP

_TEXT ENDS
END
