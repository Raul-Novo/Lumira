; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN x64_initialize_legacy:PROC, smp_secondary_bootstrap:PROC
PUBLIC x64_limine_ap_entry, x64_limine_publish

LIMINE_MP_EXTRA_ARGUMENT EQU 18h
LIMINE_MP_GOTO_ADDRESS EQU 10h

_TEXT SEGMENT

; Microsoft x64: RCX is the aligned MP record, RDX the entry, R8 the opaque
; argument. Keep both externally observed writes here, so an optimizer can't
; eliminate the argument store. The locked XCHG publishes the mailbox, too.
x64_limine_publish PROC
  mov QWORD PTR [rcx + LIMINE_MP_EXTRA_ARGUMENT], r8
  xchg QWORD PTR [rcx + LIMINE_MP_GOTO_ADDRESS], rdx
  ret
x64_limine_publish ENDP

; Limine System V: RDI points to limine_mp_info on the inherited CR3.
; Read the sole borrowed field. Then pass the kernel-owned pointer in RCX
; on the temporary loader stack. There is no return path into Limine.
x64_limine_ap_entry PROC
  cli
  cld
  mov rcx, QWORD PTR [rdi + LIMINE_MP_EXTRA_ARGUMENT]
  test rcx, rcx
  jz missing_argument
  and rsp, -16
  xor ebp, ebp
  sub rsp, 20h
  call x64_initialize_legacy
  call smp_secondary_bootstrap
  ud2
missing_argument:
  hlt                       ; IF remains clear. The BSP reports the timeout.
  jmp missing_argument
x64_limine_ap_entry ENDP

_TEXT ENDS
END
