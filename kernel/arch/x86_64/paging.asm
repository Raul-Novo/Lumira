; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC x64_paging_capabilities, x64_paging_root
PUBLIC x64_paging_pat
PUBLIC x64_paging_switch, x64_paging_invalidate, x64_paging_compare_exchange
PUBLIC x64_ap_activate
EXTERN smp_secondary_online:PROC
_TEXT SEGMENT

; Return MAXPHYADDR (36..52), or 0. RBX is preserved across CPUID.
x64_paging_capabilities PROC FRAME
  push rbx
  .pushreg rbx
  pushfq
  .allocstack 8              ; Saved flags occupy a described stack slot.
  .endprolog
  mov rax, QWORD PTR [rsp]
  test eax, 200h              ; IF must remain clear.
  jnz unsupported
  mov rax, cr4
  test eax, 21000h            ; LA57 and PCIDE unsupported in this stage.
  jnz unsupported
  mov eax, 80000000h
  cpuid
  cmp eax, 80000008h
  jb unsupported
  mov eax, 80000001h
  cpuid
  test edx, 100000h           ; NX support.
  jz unsupported
  mov ecx, 0c0000080h
  rdmsr
  test eax, 800h              ; EFER.NXE must already be enabled by Limine.
  jz unsupported
  mov eax, 80000008h
  cpuid
  and eax, 0ffh
  cmp eax, 36
  jb unsupported
  cmp eax, 52
  ja unsupported
  add rsp, 8
  pop rbx
  ret
unsupported:
  xor eax, eax
  add rsp, 8
  pop rbx
  ret
x64_paging_capabilities ENDP

x64_paging_pat PROC FRAME
  push rbx
  .pushreg rbx
  .endprolog
  mov eax, 1
  cpuid
  test edx, 10000h          ; PAT is enumerated by CPUID.01H:EDX[16].
  jz pat_absent
  mov ecx, 277h
  rdmsr
  shl rdx, 32
  or rax, rdx
  pop rbx
  ret
pat_absent:
  xor eax, eax
  pop rbx
  ret
x64_paging_pat ENDP

x64_paging_root PROC
  mov rax, cr3
  ret
x64_paging_root ENDP

; Clear PGE before CR3 to invalidate inherited global translations. No stack
; accesses. Both entrants use the same write protection and flush policy.
INSTALL_ROOT MACRO
  mov rax, cr0
  or rax, 10000h             ; Supervisor writes obey read-only PTEs.
  mov cr0, rax
  mov rax, cr4
  and rax, -129              ; CR4.PGE=0; PCIDE was checked clear.
  mov cr4, rax
  mov cr3, rcx
ENDM

; Caller has checked capabilities and mapped every live dependency.
x64_paging_switch PROC
  INSTALL_ROOT
  ret
x64_paging_switch ENDP

; Microsoft x64: RCX = root, RDX = new stack top, R8 = mailbox. The old
; stack is no longer mapped after INSTALL_ROOT. This is an unwind boundary.
x64_ap_activate PROC
  INSTALL_ROOT
  mov rsp, rdx
  xor ebp, ebp
  sub rsp, 20h
  mov rcx, r8
  call smp_secondary_online
  ud2
x64_ap_activate ENDP

; RCX = canonical virtual address in the current non-PCID CR3.
x64_paging_invalidate PROC
  invlpg BYTE PTR [rcx]
  ret
x64_paging_invalidate ENDP

; RCX = aligned PTE, RDX = expected, R8 = desired. Atomic with hardware
; page walks and A/D updates. RAX returns the previous PTE in both cases.
x64_paging_compare_exchange PROC
  mov rax, rdx
  lock cmpxchg QWORD PTR [rcx], r8
  ret
x64_paging_compare_exchange ENDP
_TEXT ENDS
END
