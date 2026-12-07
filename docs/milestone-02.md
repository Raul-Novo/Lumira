# Hito 2 — Tablas de CPU y excepciones

Fecha de verificación: **13 de noviembre de 2026**, Windows x64, QEMU TCG/Q35,
un vCPU `qemu64` y 256 MiB. Se mantiene Limine 12.9.6, UEFI, PE32+, C23/MASM,
NMAKE y la ABI Microsoft x64.

## Resultado

El BSP instala GDT, TSS e IDT propias antes de consultar el mapa de arranque.
Comprueba los registros de descriptores y segmentos mediante lectura del hardware.
Los 256 vectores llegan a stubs terminales con shadow space y metadata de unwind.
Hay pilas separadas para doble fallo, NMI y machine check; el doble fallo se ha
inducido y el kernel ha comprobado que su frame queda dentro de IST1.

Las pruebas no simulan las excepciones mediante llamadas C: ejecutan `UD2`, una
lectura de la página cero no mapeada y una lectura con el gate de `#PF` no presente.
Solo un frame válido y coincidente con la prueba produce `LUMIRA:FAULT:EXPECTED`
y salida QEMU 35. El arranque normal de prueba sigue exigiendo salida 33.

| Variante | Compilación y PE | Tests C y cinco tests Python | Boot / #UD / #PF / #DF |
| --- | --- | --- | --- |
| MSVC Debug | PASS | PASS | PASS / PASS / PASS / PASS |
| MSVC Release | PASS | PASS | PASS / PASS / PASS / PASS |
| clang-cl Debug | PASS | PASS | PASS / PASS / PASS / PASS |
| clang-cl Release | PASS | PASS | PASS / PASS / PASS / PASS |
| Intel ICX Release | PASS | PASS | PASS / PASS / PASS / PASS |

El análisis de C propio con clang-tidy y el formato con clang-format pasan.
Se inspeccionó con `llvm-readobj` la metadata de los 256 stubs y el frame temporal
de la carga de tablas. Los informes están en `build/reports/msvc/Debug/`.
No se ha probado un unwinder ni se declara recuperación de excepciones.

Extracto real del doble fallo MSVC Debug:

```text
CPU:TABLES:OK
LUMIRA:BOOT:OK
EXCEPTION:VECTOR=0x0000000000000008
EXCEPTION:ERROR=0x0000000000000000
EXCEPTION:RIP=0xffffffff80001b08
EXCEPTION:RSP=0xffffffff80016f78
EXCEPTION:CR2=0x0000000000000000
LUMIRA:FAULT:EXPECTED
```

Las direcciones dependen de la build. Los logs serie completos y los resultados
del runner permanecen en `build/logs/<toolchain>/<config>/qemu-256*.log` y
`build-test.log`. Los diagnósticos del firmware pueden preceder a los del kernel.

## Cambios y reproducción

Nuevos archivos: `include/lumira/cpu.h`, `include/lumira/diagnostic.h`,
`kernel/arch/x86_64/cpu.c`, `cpu_internal.h`, `tables.asm`, `exceptions.asm`,
`kernel/core/diagnostic.c` y los documentos de este hito y su contrato.

Se modificaron `entry.asm`, `main.c`, el contrato y validador de boot, los tests
de boot/imagen, `Makefile`, el generador de imagen, el verificador PE y el runner
QEMU. README y los documentos de arquitectura, arranque y desarrollo reflejan el
nuevo estado. El diagnóstico compartido evita duplicar el tratamiento de errores
de UART entre el core y los handlers.

Comandos de compilación y prueba:

```powershell
.\tools\Build.ps1 -Target test -Configuration Debug
.\tools\Build.ps1 -Target test -Configuration Release
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Debug
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Release
Enable-Intel
.\tools\Build.ps1 -Target test -Toolchain intel -Configuration Release
.\tools\Build.ps1 -Target analyze
llvm-readobj --unwind build/obj/msvc/Debug/exceptions.obj
llvm-readobj --unwind build/obj/msvc/Debug/tables.obj
llvm-readobj --sections --symbols build/obj/msvc/Debug/exceptions.obj
```

`nmake test` incluye las cuatro VMs. Para repetir un fallo concreto sin recompilar:

```powershell
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Fault ud2
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Fault pf
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Fault df
```

Se corrigieron operandos MASM de LGDT/LIDT, el splatting de un único argumento
PowerShell e includes directos requeridos por el análisis. La inspección PE detectó
que `_CONST` no imponía solo lectura; la tabla de direcciones de stubs se movió
a `.rdata` con atributo READ explícito. Los tests ahora rechazan `.rdata/.pdata`
escribibles o ejecutables. No se silenciaron warnings del código propio.

## Límites y siguiente tarea

Los handlers no pueden reanudar ejecución, no conservan el contexto completo y
no atienden IRQs. IF sigue deshabilitado. No se han inyectado NMI, machine check,
excepciones anidadas ni fallos durante la transición de tablas. Tampoco hay guard
pages, SMP, scheduler, heap, aislamiento de módulos ni pruebas en hardware físico.
El [contrato CPU](cpu-contract.md) describe las precondiciones y la ventana de
instalación que todavía depende del entorno del cargador.

La próxima tarea es copiar el mapa a tipos propios e implementar asignación y
liberación de páginas físicas de 4 KiB con pruebas de agotamiento, doble liberación,
rangos reservados y consistencia. Las páginas del kernel y del bootloader seguirán
excluidas hasta una política de reclamación explícita. El objetivo global de Lúmira
sigue en desarrollo; este hito no implica un sistema operativo de escritorio completo.
