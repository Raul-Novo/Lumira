# Hito 7 — Interrupción periódica y retorno en el BSP

El kernel obtiene la página del APIC local de `IA32_APIC_BASE`, la mapea con
UC fuerte y controla su temporizador en modo periódico. Un stub MASM preserva
el contexto legado y devuelve el control con `IRETQ`. La lógica de la IDT y
del frame permanecen privadas del módulo CPU. El HAL conserva la propiedad de
los registros del dispositivo. [Contrato del temporizador](local-timer.md)

## Verificación

El 24 de noviembre de 2026 pasaron las cinco configuraciones PE32+ sin imports.

| Configuración | Suites C | Pruebas de imagen | QEMU a 256 MiB | Ticks en el smoke |
| --- | --- | --- | --- | --- |
| MSVC Debug | 5 de 5 | 6 de 6 | 9 de 9 | 8 |
| MSVC Release | 5 de 5 | 6 de 6 | 9 de 9 | 8 |
| clang-cl Debug | 5 de 5 | 6 de 6 | 9 de 9 | 8 |
| clang-cl Release | 5 de 5 | 6 de 6 | 9 de 9 | 8 |
| Intel ICX Release | 5 de 5 | 6 de 6 | 9 de 9 | 8 |

También pasaron los smoke tests MSVC Release a 128 y 512 MiB, para un total de
47 escenarios de matriz. `clang-format`, `clang-tidy` y las suites hospedadas
de memoria con ASan y UBSan completaron la verificación.

La prueba de arranque arma el temporizador y entra ocho veces en `STI; HLT`.
El contador debe avanzar en cada retorno. El probe comprueba los siete GPR
volátiles, RSP, IF, DF, CF, XMM0, XMM5 y MXCSR. El handler confirma cada tick
con EOI y el core desarma el temporizador antes de terminar la prueba.

En una ejecución adicional de MSVC Debug, `-d int` registró ocho entregas
`Servicing hardware INT=0xe0` en CPL 0. El log serie de esa VM contiene
`TIMER:IRQ:COUNT=0x0000000000000008`, `TIMER:IRQ:RETURN:OK` y `LUMIRA:BOOT:OK`.
La imagen normal también alcanzó `TIMER:XAPIC:READY` y `LUMIRA:BOOT:OK`
con el temporizador enmascarado y conservó el estado de espera del BSP.

`llvm-readobj` muestra `PUSH_MACHFRAME` sin código de error y 544 bytes de
reserva en la entrada del temporizador, además de los slots para GPR volátiles.
`llvm-objdump` muestra `FXSAVE64`, `FXRSTOR64` e `IRETQ`. Estos resultados
verifican la forma binaria de la entrada. El kernel aún carece de unwinder.

Los tests de host usan un lector independiente de PTEs para comprobar la
selección UC en dos distribuciones PAT, permisos RW/NX, conservación de flags,
rechazo de PAT incompatible y devolución de las tablas del mapping de MMIO.
Se corrigió un diagnóstico de MSVC al combinar valores de enumeraciones
distintas. Los masks de APIC usan `uint32_t` y los vectores se convierten
explícitamente al tipo del registro.

## Cambios y reproducción

- `kernel/arch/x86_64/irq.asm`, `cpu.c` y sus cabeceras implementan el registro
  del handler, las entradas que retornan y el probe de contexto.
- `include/lumira/local_timer.h`, `kernel/hal/x86_64/local_timer.c` y
  `apic_base.asm` implementan el dispositivo y su descubrimiento.
- `kernel/arch/x86_64/paging.asm`, `kernel/mm/vmm.c` y `include/lumira/vmm.h`
  incorporan la selección UC. `tests/vmm_test.c` cubre la codificación de PTEs.
- El core mapea y configura el dispositivo durante el arranque. NMAKE y el
  runner QEMU verifican la ruta y el contrato se documenta en `docs/`.

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke
.\tools\Build.ps1 -Target analyze
.\tools\Test-Matrix.ps1 -IncludeIntel
.\build\temp\Trace-TimerIrq.ps1 -Variant msvc/Debug -Smoke
.\build\temp\Observe-NormalTimerBoot.ps1 -Variant msvc/Debug
llvm-readobj --unwind build/obj/msvc/Debug/irq.obj
llvm-objdump -d --x86-asm-syntax=intel build/obj/msvc/Debug/irq.obj
git diff --check
```

Los scripts de observación son copias del runner preparadas para la verificación
y se archivan junto a los logs. Se ejecutan desde la raíz del repositorio.

## Límites

La configuración comprobada es QEMU Q35 con un BSP y xAPIC activo. El smoke
habilita IF solo durante la espera de ticks. La imagen normal arma el APIC
local con las fuentes enmascaradas. Quedan pendientes la calibración de tiempo,
el enrutamiento general de dispositivos y la sincronización antes del scheduler.
