# Hito 4 — Tablas propias y protección de memoria

Fecha de verificación: **14 de noviembre de 2026**. Windows x64, QEMU TCG/Q35,
un vCPU `qemu64`, UEFI y Limine 12.9.6. Se mantiene el kernel C23/MASM, PE32+,
ABI Microsoft x64, MSVC oficial y NMAKE.

## Implementación

El kernel construye un árbol propio de cuatro niveles con páginas de 4 KiB,
cambia realmente CR3 y sigue ejecutándose sobre ese árbol. PMM suministra las
páginas de tablas y el handle opaco; VMM no conoce Limine ni las secciones PE.
Un parser acotado de headers residentes produce las regiones que el core mapea.

La imagen se mapea con código RO/X, datos RW/NX y constantes/headers RO/NX. Se
comprueban los permisos de direcciones reales del kernel y se elimina su alias
HHDM. El mapeo directo propio incluye únicamente memoria usable, RW/NX. Las
respuestas de boot se retiran explícitamente antes de perder sus mappings.

Map/protect/unmap/query funcionan sobre el árbol propio. La falta de memoria al
crear niveles intermedios revierte las asignaciones sin publicar una rama parcial.
Unmap devuelve tablas vacías después de invalidar la TLB local. Destruir un árbol
inactivo libera sus tablas y handle, conservando las páginas de datos del caller.

## Verificación

| Variante | Build PE32+ | Cuatro suites C y seis tests Python | Siete arranques QEMU |
| --- | --- | --- | --- |
| MSVC Debug | PASS | PASS | PASS |
| MSVC Release | PASS | PASS | PASS |
| clang-cl Debug | PASS | PASS | PASS |
| clang-cl Release | PASS | PASS | PASS |
| Intel ICX Release | PASS | PASS | PASS |

Los siete escenarios a 256 MiB son boot, `#UD`, `#PF` por página cero, `#DF`,
escritura RO, ejecución NX y acceso tras unmap. Dos arranques MSVC Release
adicionales comprueban 128 y 512 MiB: **37 escenarios correctos** en la matriz.
La prueba de 64 MiB fallida del hito 3 sigue documentada como límite del entorno
de arranque; no se atribuye soporte nuevo a ese tamaño.

Cada VM exige cambio de CR3, permisos de la imagen, pruebas PMM y una secuencia
VMM que mapea una página, escribe por alias, remapea la misma dirección a otra
página y comprueba que no se lee la traducción anterior. Cambia permisos a RO,
los restablece a RW, elimina el mapping y verifica recuperación de páginas de
tablas. Los escenarios RO/unmap precargan la TLB antes de modificar el árbol.

Las tres pruebas negativas de memoria provocan excepciones reales. El handler
verifica vector 14, error 3/17/0, CR2 esperado y RIP exacto. Solo entonces produce
salida QEMU 35; timeout, reset o un fallo diferente no pasan.

Ejemplo real de la prueba NX, MSVC Debug (las direcciones de pila varían por build):

```text
VMM:CR3=0x0000000000081000
VMM:TABLES=0x0000000000000070
VMM:SELFTEST:OK
VMM:READY
LUMIRA:BOOT:OK
EXCEPTION:VECTOR=0x000000000000000e
EXCEPTION:ERROR=0x0000000000000011
EXCEPTION:RIP=0xffffc00000000000
EXCEPTION:CR2=0xffffc00000000000
LUMIRA:FAULT:EXPECTED
```

Los tests hospedados incluyen un decodificador de tablas independiente de
`vmm_query`, límites canónicos/MAXPHYADDR, rollback en cada nivel, reclamación
de tablas, 10000 operaciones contra un modelo y headers PE inválidos/truncados.
ASan/UBSan pasan sobre PMM, VMM y parser. El modelo PMM de 30000 operaciones y
las pruebas anteriores siguen pasando. Los hooks privilegiados solo se sustituyen
en host; las pruebas QEMU enlazan las rutinas MASM reales.

clang-format y clang-tidy pasan para código propio, sin desactivar checks. Se
inspeccionan desensamblado Intel y unwind de `paging.obj`; el slot temporal de
RFLAGS está descrito y RBX se preserva. No se afirma que exista un unwinder del
kernel. Los informes están en `build/reports/msvc/Debug/paging-*.txt`.

## Cambios y reproducción

Nuevos: `include/lumira/vmm.h`, `include/lumira/kernel_image.h`,
`kernel/mm/vmm.c`, `kernel/boot/image.c`, `kernel/arch/x86_64/paging.h`,
`paging.asm`, `kernel/core/virtual_startup.c`, `tests/vmm_test.c` y
`docs/virtual-memory.md`.

Se amplían boot, core, CPU/MASM y sus contratos para la retirada de respuestas y
las pruebas RO/NX/unmap. Se actualizan Makefile, runner QEMU, generador/verificador
de imagen, tests y documentación. `Test-PmmSanitizers.ps1` se renombra a
`Test-MemorySanitizers.ps1` y cubre ambos gestores y el parser. No cambian las
dependencias externas ni sus licencias. Se conserva el wallpaper original.

Comandos ejecutados desde la raíz:

```powershell
.\tools\Build.ps1 -Target image -Configuration Debug
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke
.\tools\Build.ps1 -Target test -Configuration Debug
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Test-Matrix.ps1 -IncludeIntel
llvm-readobj --unwind build/obj/msvc/Debug/paging.obj
llvm-objdump -d --x86-asm-syntax=intel build/obj/msvc/Debug/paging.obj
git diff --check
```

Tras ajustar la metadata de unwind se repiten `Build.ps1 -Target test` para las
variantes cuyo `paging.obj` era anterior al cambio y los smoke MSVC Release de
128/512 MiB. Los logs finales por variante corresponden al código corregido.

## Límites y siguiente dependencia

No hay heap, reserva de regiones virtuales, user mode, swapping, page faults
recuperables, guard pages, SMP/TLB shootdown, PCID, LA57 ni páginas grandes.
Se exige NX. Los errores fatales de bootstrap detienen el kernel; no activan una
raíz incompleta. Solo los árboles inactivos tienen destrucción soportada.

La memoria del cargador sigue reservada aunque ya no se usen sus tablas. ACPI,
framebuffer y MMIO necesitarán APIs de mapeo y políticas de caché específicas.
No se afirma W^X global para aliases creados por futuros consumidores ni
aislamiento entre componentes del kernel. No se ha probado hardware físico.

La siguiente dependencia es un asignador de regiones virtuales y heap con
propiedad explícita, limpieza y guard pages. El
[contrato de memoria virtual](virtual-memory.md) define las precondiciones que
deberán respetar esos consumidores.
