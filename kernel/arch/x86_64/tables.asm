; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
EXTERN hal_halt:PROC
PUBLIC x64_load_tables, x64_read_tables
PUBLIC cpu_xapic_id
PUBLIC x64_test_ud2, x64_test_page, k_x64_test_ud2_site, k_x64_test_page_site
PUBLIC x64_test_write, x64_test_read, x64_test_execute
PUBLIC k_x64_test_write_site, k_x64_test_read_site
PUBLIC x64_test_breakpoint, k_x64_test_breakpoint_resume
_TEXT SEGMENT

; Microsoft x64: RCX=GDTR (10 readable bytes), RDX=IDTR (10 readable bytes).
; Ring 0, IF=0. GDT has code=8, data=10h, TSS=18h. Clobbers RAX only.
; The far transfer consumes the 16-byte temporary frame; resumed code has its
; own leaf range so its unwind state again points at the original return address.
x64_load_tables PROC FRAME
  sub rsp, 10h
  .allocstack 10h
  .endprolog
  lgdt FWORD PTR [rcx]
  lea rax, x64_tables_resume
  mov QWORD PTR [rsp], rax
  mov QWORD PTR [rsp + 8], 8
  db 48h  ; REX.W: RETF pops 64-bit RIP and selector slots.
  retf
x64_load_tables ENDP

x64_tables_resume PROC
  mov ax, 10h
  mov ds, ax
  mov es, ax
  mov ss, ax
  mov ax, 18h
  ltr ax
  lidt FWORD PTR [rdx]
  ret
x64_tables_resume ENDP

; Leaf. RCX points to 26 writable bytes. No nonvolatile register changes.
x64_read_tables PROC
  sgdt [rcx]
  sidt [rcx + 10]
  str WORD PTR [rcx + 20]
  mov ax, cs
  mov WORD PTR [rcx + 22], ax
  mov ax, ss
  mov WORD PTR [rcx + 24], ax
  ret
x64_read_tables ENDP

; Initial xAPIC ID from CPUID.1:EBX. Validate the APIC capability and the
; active IA32_APIC_BASE mode before trusting the eight-bit hardware ID.
cpu_xapic_id PROC FRAME
  push rbx
  .pushreg rbx
  .endprolog
  mov eax, 1
  cpuid
  and edx, 220h
  cmp edx, 220h
  jne apic_id_unsupported
  mov ecx, 1bh
  rdmsr
  and eax, 0c00h            ; Global enable set, x2APIC mode clear.
  cmp eax, 800h
  jne apic_id_unsupported
  mov eax, ebx
  shr eax, 24
  pop rbx
  ret
apic_id_unsupported:
  mov eax, -1
  pop rbx
  ret
cpu_xapic_id ENDP

; Intentional test faults, invoked only by an exact boot test command.
x64_test_breakpoint PROC
  int 3
k_x64_test_breakpoint_resume LABEL BYTE
  ; The test expects fatal dispatch; a mistaken resume must fail distinctly.
  ud2
x64_test_breakpoint ENDP

x64_test_ud2 PROC
k_x64_test_ud2_site LABEL BYTE
  ud2
  jmp hal_halt
x64_test_ud2 ENDP

x64_test_page PROC
  xor eax, eax
k_x64_test_page_site LABEL BYTE
  mov rax, QWORD PTR [rax]  ; Base revision 6 has no low identity mapping.
  jmp hal_halt
x64_test_page ENDP

x64_test_write PROC
k_x64_test_write_site LABEL BYTE
  mov QWORD PTR [rcx], 0
  jmp hal_halt
x64_test_write ENDP

x64_test_read PROC
k_x64_test_read_site LABEL BYTE
  mov rax, QWORD PTR [rcx]
  jmp hal_halt
x64_test_read ENDP

x64_test_execute PROC
  jmp rcx
x64_test_execute ENDP
_TEXT ENDS
END
