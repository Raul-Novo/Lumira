; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC cpu_irq_save, cpu_irq_restore, cpu_irq_enabled, cpu_irq_enable, cpu_irq_idle_once

IRQ_IF EQU 200h

_TEXT SEGMENT

; A pending IRQ can arrive before CLI and returns normally. The token still
; describes the interrupted caller. Copy only IF; never export other flags.
cpu_irq_save PROC FRAME
  pushfq
  .allocstack 8
  .endprolog
  cli
  mov rax, QWORD PTR [rsp]
  and eax, IRQ_IF
  add rsp, 8
  ret
cpu_irq_save ENDP

; Restore only the maskable interrupt state. STI's interrupt shadow covers RET.
cpu_irq_restore PROC
  test ecx, IRQ_IF
  jz restore_disabled
  sti
  ret
restore_disabled:
  cli
  ret
cpu_irq_restore ENDP

cpu_irq_enabled PROC FRAME
  pushfq
  .allocstack 8
  .endprolog
  mov rax, QWORD PTR [rsp]
  shr eax, 9
  and eax, 1
  add rsp, 8
  ret
cpu_irq_enabled ENDP

; For a new outer execution context with no saved IF token. STI protects RET.
cpu_irq_enable PROC
  sti
  ret
cpu_irq_enable ENDP

; Ring 0, IF=0 on entry. STI inhibits maskable IRQ recognition through the
; immediately following HLT. A pending IRQ cannot land in a check/sleep gap.
; IRETQ returns to CLI, restoring the caller's masked state before RET.
cpu_irq_idle_once PROC
  sti
  hlt
  cli
  ret
cpu_irq_idle_once ENDP

_TEXT ENDS
END
