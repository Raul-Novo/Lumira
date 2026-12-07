; SPDX-License-Identifier: MIT
OPTION CASEMAP:NONE
PUBLIC hal_local_apic_physical
_TEXT SEGMENT

; Discover the calling CPU's already enabled xAPIC. Do not change IA32_APIC_BASE or
; attempt a transition out of x2APIC. Preserve RBX across CPUID.
hal_local_apic_physical PROC FRAME
  push rbx
  .pushreg rbx
  .endprolog
  mov eax, 1
  cpuid
  and edx, 220h             ; CPUID MSR and APIC.
  cmp edx, 220h
  jne no_apic
  mov ecx, 1bh             ; IA32_APIC_BASE.
  rdmsr
  mov ecx, eax
  and ecx, 0c00h           ; x2APIC mode and global enable; ignore BSP flag.
  cmp ecx, 800h
  jne no_apic
  shl rdx, 32
  or rax, rdx
  mov rdx, 000ffffffffff000h
  and rax, rdx
  pop rbx
  ret
no_apic:
  xor eax, eax
  pop rbx
  ret
hal_local_apic_physical ENDP
_TEXT ENDS
END
