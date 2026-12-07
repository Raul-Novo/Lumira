# Hito 12 · Arranque de procesadores secundarios

El kernel solicita Limine MP, valida los identificadores xAPIC y publica una
entrada para cada AP. Cada procesador secundario abandona su pila provisional,
activa la raíz de páginas del kernel, instala GDT, IDT y TSS propias y confirma
su arranque al BSP. Cada AP queda estacionado en su pila privada.

## Qué se comprueba

- La suite hospedada valida una topología con el BSP fuera de la primera
  posición, el caso de una CPU y el rechazo de duplicados, AP ya publicados,
  modo x2APIC, ausencia de BSP, entradas nulas y recuentos inválidos.
  La salida se conserva cuando falla la validación.
- El BSP comprueba las guardas y los permisos RW/NX de las regiones de cada
  AP. El AP comprueba su ID, el CR3 instalado, la pertenencia de una variable
  local a su pila y la lectura de GDTR, IDTR, TR, CS, SS y del descriptor TSS.
  Los resultados se publican antes de `SMP:READY`.
- El runner compara la topología esperada con la presente en el log y exige
  un registro distinto de pila y tablas por AP. Continúan las pruebas de
  memoria, temporizador, desalojo y excepciones del BSP.

## Archivos y comandos

| Área | Archivos |
| --- | --- |
| Adaptador MP | `include/lumira/boot.h`, `kernel/boot/limine.c`, `kernel/boot/mp_validate.c`, `kernel/boot/limine_ap.asm` |
| Preparación y espera | `kernel/core/smp_startup.c`, `kernel/core/virtual_startup.c`, `kernel/core/arena_startup.c` |
| Raíz y estado de CPU | `kernel/arch/x86_64/paging.asm`, `kernel/arch/x86_64/entry.asm`, `kernel/arch/x86_64/smp_state.asm`, `kernel/arch/x86_64/cpu.c`, `kernel/arch/x86_64/tables.asm` |
| Pruebas | `tests/boot_test.c`, `tools/Run-Qemu.ps1`, `tools/Test-Matrix.ps1`, `tools/Test-MemorySanitizers.ps1` |
| Contratos | [Arranque SMP](smp-startup.md), [arranque Limine](boot-contract.md), [memoria virtual](virtual-memory.md), [CPU](cpu-contract.md) |

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke -TimeoutSeconds 18
.\tools\Build.ps1 -Target analyze
.\tools\Test-Matrix.ps1 -IncludeIntel
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 512 -CpuCount 32 -Smoke -TimeoutSeconds 60
llvm-objdump -dr --x86-asm-syntax=intel build/obj/msvc/Debug/limine_ap.obj
llvm-objdump -dr --x86-asm-syntax=intel build/obj/msvc/Debug/paging.obj
git diff --check
```

La primera prueba con cuatro CPU expuso que el test de arena exigía un
estado final vacío. El arranque ya había reservado las regiones permanentes
de los AP. La prueba compara ahora con los contadores tomados antes de sus
propias asignaciones. El análisis estático detectó un include transitivo
de la arena en el core de memoria virtual. Se añadió el include directo.

Intel ICX eliminó la escritura C de `extra_argument` en la primera variante
del adaptador. QEMU reprodujo una excepción de página del AP con el puntero
nulo y triple fallo antes de instalar su IDT. El listado de ICX confirmó la
ausencia de la escritura. El helper MASM escribe ahora el argumento y después
publica la entrada con `XCHG`. La entrada MASM estaciona localmente a un AP si
encuentra un argumento nulo. Se verificaron los arranques de dos y cuatro CPU
con Intel ICX tras aplicar la corrección.

## Resultados del 24 de noviembre de 2026

| Toolchain | Configuración | Suites C de host | Pruebas de imagen | Escenarios QEMU |
| --- | --- | ---: | ---: | ---: |
| MSVC | Debug | 6 | 6 | 11 |
| MSVC | Release | 6 | 6 | 11 |
| clang-cl | Debug | 6 | 6 | 11 |
| clang-cl | Release | 6 | 6 | 11 |
| Intel ICX | Release | 6 | 6 | 11 |

Pasaron los 55 escenarios de la tabla y los cuatro adicionales de la matriz.
Estos cubrieron los smoke con 128 y 512 MiB, ocho CPU y un doble fallo del
BSP con tres AP estacionados. También pasaron el análisis estático, la suite
hospedada con ASan/UBSan y la comprobación de PE32+ AMD64 sin imports.

Fuera de la matriz, el smoke con 32 CPU en MSVC Release reunió 31 AP, cada uno
con su propia pila y tablas. La imagen normal con cuatro CPU reunió tres AP
y alcanzó `LUMIRA:BOOT:OK`. La imagen aislada que dejó un AP en Limine agotó
el plazo y emitió `SMP:AP:FAIL=0x0000000000000006` y `SMP:WAIT:FAIL`, sin llegar
al arranque completo. Se inspeccionaron el `MOV` y el `XCHG` de publicación,
el cambio de CR3 y RSP y el `XCHG` del resultado del AP. `Default.png` y la
plantilla UEFI VARS conservaron su hash.

## Límites y siguiente dependencia

Los AP comparten la raíz del kernel y solo usan sus regiones permanentes.
La planificación, los temporizadores de kernel y las operaciones sobre
asignadores y tablas dinámicas siguen limitados al BSP. La siguiente
dependencia es configurar el APIC local de cada AP y comprobar la entrega
y el retorno de IPIs antes de habilitar trabajo concurrente.
