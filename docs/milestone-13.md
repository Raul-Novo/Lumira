# Hito 13 · IPIs entre el BSP y los AP

El arranque prepara un mapeo UC común y cada procesador configura su propio
xAPIC. El BSP envía dos IPIs físicas a cada AP por el vector `0xe1`. El AP
reconoce la entrega, verifica su retorno desde MASM y contesta con una IPI
al BSP. El encuentro se completa después de comprobar las respuestas de
todos los AP y de confirmar su identidad. La misma ruta funciona en la
imagen normal y en las imágenes de prueba.

## Qué se comprueba

- El BSP recibe exactamente dos respuestas por AP. Cada AP publica dos
  retornos y confirma la restauración de los registros volátiles, RSP,
  `IF`, `DF`, `CF`, XMM0, XMM5 y MXCSR antes de responder.
- El runner mantiene las comprobaciones de topología, memoria y fallos
  deliberados. La imagen de una CPU confirma cero respuestas y los códigos
  de rechazo de destino propio y de difusión.
- La suite hospedada comprueba la inicialización y la construcción del ICR
  en un fixture de registros. Verifica que un ICR ocupado conserva las dos
  mitades del comando y que EOI se escribe antes del callback.

## Archivos y comandos

| Área | Archivos |
| --- | --- |
| Controlador xAPIC | `include/lumira/local_apic.h`, `kernel/hal/x86_64/local_apic.c`, `kernel/hal/x86_64/apic_registers.h`, `kernel/hal/x86_64/apic_base.asm` |
| Entrega y retorno | `kernel/arch/x86_64/cpu.c`, `kernel/arch/x86_64/irq.asm` |
| Protocolo de arranque | `kernel/core/smp_startup.c`, `kernel/core/virtual_startup.c`, `kernel/boot/mp_validate.c` |
| Pruebas | `tests/platform_clock_test.c`, `tests/boot_test.c`, `tools/Run-Qemu.ps1`, `tools/Test-MemorySanitizers.ps1` |
| Contratos | [IPI](interprocessor-interrupts.md), [SMP](smp-startup.md), [temporizador](local-timer.md) |

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke -TimeoutSeconds 20
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Test-Matrix.ps1 -IncludeIntel
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 512 -CpuCount 32 -Smoke -TimeoutSeconds 60
llvm-readobj --unwind build/obj/msvc/Debug/irq.obj
llvm-objdump -dr --x86-asm-syntax=intel build/obj/msvc/Debug/irq.obj
git diff --check
```

La primera prueba de análisis señaló operandos con signo en la máscara
LVT. Se cambió la constante a `uint32_t`. MSVC C rechazó `alignas` en el
fixture de host. Se aplicó `__declspec(align(4096))`, con la extensión de
alineación que ya emplea el kernel y que admiten las tres toolchains.

## Resultados del 24 de noviembre de 2026

| Toolchain | Configuración | Suites C de host | Pruebas de imagen | Escenarios QEMU |
| --- | --- | ---: | ---: | ---: |
| MSVC | Debug | 6 | 6 | 11 |
| MSVC | Release | 6 | 6 | 11 |
| clang-cl | Debug | 6 | 6 | 11 |
| clang-cl | Release | 6 | 6 | 11 |
| Intel ICX | Release | 6 | 6 | 11 |

Pasaron los 55 escenarios de las cinco variantes y los cuatro adicionales de
la matriz. Pasaron también el análisis estático, los tests hospedados con
ASan/UBSan y la validación de PE32+ AMD64 sin imports. LLVM confirmó la
metadata de unwind y las instrucciones `FXSAVE64`, `FXRSTOR64` e `IRETQ` del
stub de IPI. `Default.png` y la plantilla UEFI VARS conservaron sus hashes.

El smoke adicional con 32 CPU completó 62 intercambios con 31 AP. El arranque
normal con cuatro CPU completó seis y llegó a `LUMIRA:BOOT:OK`. En una imagen
aislada se omitió EOI en el receptor AP con ID 1. La primera ronda retornó
y la segunda agotó su plazo. El BSP registró una respuesta y `SMP:IPI:FAIL`
para ese AP. La imagen no completó el arranque.

## Siguiente dependencia

Usar la ruta de IPI para invalidar traducciones TLB remotas y confirmar
la invalidación antes de reutilizar las páginas. Los cambios de mapeo,
asignadores y planificación siguen en el BSP.
