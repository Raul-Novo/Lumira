# Hito 3 — Asignación de páginas físicas

Fecha de verificación: **14 de noviembre de 2026**, Windows x64, QEMU TCG/Q35,
un vCPU `qemu64`. Se mantienen C23/MASM, MSVC oficial, NMAKE, PE32+, ABI
Microsoft x64, UEFI y Limine 12.9.6.

## Resultado implementado

El adaptador de arranque copia el mapa validado a records propios `MemoryRange`.
El asignador físico consume esos valores mediante un handle opaco `Pmm*`, sin
dependencias de Limine ni de la HAL. Administra páginas de 4 KiB de rangos usables,
reserva su propio almacenamiento y ofrece asignación, devolución, estadísticas
y auditoría de invariantes. Los huecos físicos no consumen bits del bitmap.

Los metadatos se almacenan en páginas usables seleccionadas por el core y accedidas
mediante HHDM. Las páginas del kernel, del cargador, ACPI, framebuffer y memoria
reservada quedan excluidas. No se ha reclamado memoria de Limine ni sustituido
sus tablas de páginas.

Cada arranque de prueba asigna 128 páginas, escribe las páginas completas con
patrones distintos, las lee después, comprueba unicidad, rechaza liberar metadatos
y direcciones desalineadas, devuelve todas las páginas y verifica doble liberación
y recuperación del contador inicial. Solo entonces emite `PMM:SELFTEST:OK`.

## Verificación observada

| Variante | Compilación y PE | Tres tests C y cinco tests Python | Boot / #UD / #PF / #DF |
| --- | --- | --- | --- |
| MSVC Debug | PASS | PASS | PASS / PASS / PASS / PASS |
| MSVC Release | PASS | PASS | PASS / PASS / PASS / PASS |
| clang-cl Debug | PASS | PASS | PASS / PASS / PASS / PASS |
| clang-cl Release | PASS | PASS | PASS / PASS / PASS / PASS |
| Intel ICX Release | PASS | PASS | PASS / PASS / PASS / PASS |

Las veinte VMs de esta tabla usan 256 MiB. Dos smoke tests adicionales de MSVC
Release pasan con 128 y 512 MiB: **22 arranques correctos**. El intento con 64 MiB
falla antes de ejecutar el kernel, con panic del cargador `High memory allocator:
Out of memory`. El runner termina por timeout y lo registra como fallo. Este
tamaño no se declara soportado con el firmware y cargador actuales.

El test hospedado de PMM usa el mismo objeto que el kernel para cada toolchain.
Incluye agotamiento, reutilización, exclusión de todos los tipos no usables,
mapas dispersos, direcciones por encima de 4 GiB, metadatos de varias páginas,
límites 1/2/63/64/65/127/128/129 páginas, argumentos inválidos y salidas intactas.
Contrasta 30000 operaciones deterministas con un modelo independiente.

Una compilación hospedada separada de PMM y sus tests pasa con ASan y UBSan,
incluido stack-use-after-return y aborto ante UB. La inspección de símbolos del
objeto confirma instrumentación ASan/UBSan. Estos runtimes no se enlazan en el
kernel. No se atribuye cobertura completa ni fuzzing sostenido a esta prueba.

clang-format y clang-tidy pasan para el código propio. Ocho pruebas de naming
verifican la configuración, incluidos tipos opacos y casos negativos. Los
diagnósticos de headers externos se tratan como se explica en
[desarrollo](development.md); no se afirma ausencia de diagnósticos en todo el SDK.
La verificación PE confirma imágenes nativas sin imports ni dependencias CRT.

Extracto real de MSVC Debug, 256 MiB:

```text
MEMORY:USABLE=0x000000000ccd2000
MEMORY:ENTRIES=0x0000000000000021
PMM:SELFTEST:OK
PMM:TOTAL=0x000000000000ccd2
PMM:RESERVED=0x0000000000000002
PMM:FREE=0x000000000000ccd0
PMM:READY
LUMIRA:BOOT:OK
```

Las cantidades dependen del mapa suministrado por firmware y cargador. Los logs
completos están en `build/logs/<toolchain>/<config>/`. Los informes PE están en
`build/reports/<toolchain>/<config>/pe.json`.

## Archivos y comandos

Nuevos: `include/lumira/memory_map.h`, `include/lumira/pmm.h`, `kernel/mm/pmm.c`,
`kernel/core/physical_startup.c`, `kernel/core/startup.h`, `tests/pmm_test.c`,
`tools/Test-PmmSanitizers.ps1`, `tools/Test-Style.ps1`, este registro y
`docs/physical-memory.md`.

Modificados: contratos y adaptador de boot, `kernel/core/main.c`, tests de boot,
Makefile, scripts de build/análisis/matriz/QEMU, `.clang-tidy`, README, arquitectura,
contrato de arranque, documentación de desarrollo e inventario legal. El fondo
original y los avisos legales preexistentes se conservan.

Se ejecutaron estos comandos desde la raíz; `Build.ps1` invoca NMAKE y guarda logs:

```powershell
.\tools\Build.ps1 -Target test -Toolchain msvc -Configuration Debug
.\tools\Build.ps1 -Target test -Toolchain msvc -Configuration Release
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Debug
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Release
Enable-Intel
.\tools\Build.ps1 -Target test -Toolchain intel -Configuration Release
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 128 -Smoke
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 512 -Smoke
llvm-nm --undefined-only build/obj/intel/Release/pmm.obj
git diff --check
```

El intento fallido usó `Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 64 -Smoke`.
Su evidencia permanece en `build/logs/msvc/Release/qemu-64.log`.

## Problemas corregidos y límites

ICX Release introducía `_intel_fast_memset` al optimizar la inicialización del
bitmap. Una compilación aislada confirmó que `/Qfreestanding` evita esa dependencia;
se aplicó el modo freestanding al kernel Intel y Clang. El objeto PMM de Intel
resultante no contiene símbolos externos indefinidos. MSVC sigue siendo oficial.

LLVM 23 clasificaba los tags incompletos mediante `DefaultCase` y exigía un nombre
incompatible con la guía. Se corrigió la configuración y se añadieron pruebas
positivas y negativas; no se desactivó el check. Se conserva la licencia GPL de
esa configuración y se señala su modificación.

El contrato actual exige un CPU y llamadas serializadas, con IF=0 durante boot.
No hay locking, SMP, asignaciones contiguas múltiples, NUMA, reservas DMA,
zeroing automático ni memoria virtual propia. Una dirección física no lleva
generación: detectar una doble liberación inmediata no detecta una referencia
obsoleta tras reasignar la misma página. Véase el
[contrato de memoria física](physical-memory.md).

La siguiente dependencia es el gestor de memoria virtual: tablas propias,
permisos y operaciones de mapeo con invalidación TLB verificada. La memoria del
cargador seguirá reservada hasta sustituir todo su estado todavía vivo.
