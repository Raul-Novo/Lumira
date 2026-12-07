# Hito 9 — Hilos de kernel y conmutación cooperativa

El Executive puede crear hilos sobre pilas reservadas en la arena, ceder en
orden FIFO, terminar hilos y recoger sus recursos desde otra pila. El estado
de IF se conserva por contexto. Las estructuras de la cola y el frame de CPU
son privadas de sus módulos. [Contrato del planificador](cooperative-scheduler.md)

## Verificación

El 24 de noviembre de 2026 pasaron seis suites C y seis pruebas de imagen
en cada configuración. Las cinco variantes conservan PE32+ sin imports.

| Variante | Escenarios QEMU a 256 MiB | Cesiones de los hilos en el smoke |
| --- | ---: | ---: |
| MSVC Debug | 9 de 9 | 12 |
| MSVC Release | 9 de 9 | 12 |
| clang-cl Debug | 9 de 9 | 12 |
| clang-cl Release | 9 de 9 | 12 |
| Intel ICX Release | 9 de 9 | 12 |

Los smoke de MSVC Release a 128 y 512 MiB completaron 47 escenarios de
matriz. También pasaron clang-format, clang-tidy y las suites hospedadas
de memoria, PE, ACPI y tiempo bajo ASan y UBSan.

El smoke inicia dos hilos con pilas de 64 KiB. Al entrar, cada hilo comprueba
su estado y sus límites de pila. Cada turno comprueba la variable local. Ambos hilos
ceden seis veces. El probe cambia los ocho GPR no volátiles, XMM6, XMM15,
MXCSR y el control x87 antes de suspenderse. El segundo hilo cede con IF=1
y el primero con IF=0. Cada uno comprueba su estado al regresar. Otro
probe verifica el uso anidado de los tokens de interrupción.

Se verifica que las pilas son escribibles y conservan sus dos guardas, que
los hilos vivos rechazan la recogida y que ambos extremos de las pilas
desaparecen de las tablas después de liberar. Los contadores de PMM, tablas,
arena y heap se comparan antes y después. Una creación con `SIZE_MAX` de
pila fuerza `SCHEDULER_NO_VIRTUAL_SPACE` después de adquirir metadatos y
comprueba que no se publica un handle ni quedan recursos reservados.

Las herramientas LLVM inspeccionaron el objeto de conmutación. La metadata
de unwind describe una reserva de 520 bytes y los ocho pushes no volátiles.
El desensamblado comprueba `FXSAVE64`, `FXRSTOR64`, el cambio de RSP y `RET`.
El objeto del probe describe además el guardado de XMM6 y XMM15. Esto no
supone soporte de unwind cruzando pilas.

Una imagen de diagnóstico se enlazó en `build/temp/context-negative` con
un objeto MASM aislado que omite `FXRSTOR64`. Pasó el temporizador y la
prueba de rollback, luego emitió `SCHEDULER:SWITCH:FAIL` y se detuvo. El
runner terminó esa VM al alcanzar el timeout. La imagen normal, por su
parte, emitió `SCHEDULER:READY` y `LUMIRA:BOOT:OK` sin ejecutar los probes.

## Archivos y reproducción

- `kernel/executive/scheduler.c` y `include/lumira/scheduler.h` incorporan
  el ciclo de vida de los hilos y la cola cooperativa.
- `kernel/arch/x86_64/context.c`, `context_switch.asm` y `irq_state.asm`
  definen el frame inicial, la conmutación y los tokens de IRQ. Los comentarios
  MASM describen el stack, la alineación y los límites de unwind.
- `context_probe.asm` y `kernel/core/execution_startup.c` comprueban los
  estados de CPU, la alternancia y la propiedad de las pilas en QEMU.
- NMAKE, el runner y los contratos de arranque y arquitectura reflejan
  las nuevas comprobaciones. Las suites hospedadas existentes siguen vigentes.

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke -TimeoutSeconds 12
.\tools\Build.ps1 -Target analyze
.\tools\Test-Matrix.ps1 -IncludeIntel
.\build\temp\Observe-NormalSchedulerBoot.ps1 -Variant msvc/Debug
llvm-readobj --unwind build/obj/msvc/Debug/context_switch.obj
llvm-objdump -d --x86-asm-syntax=intel build/obj/msvc/Debug/context_switch.obj
llvm-readobj --unwind build/obj/msvc/Debug/context_probe.obj
git diff --check
```

Para la prueba negativa se ensambló el fichero aislado con `ml64`, se usó
el mismo comando LINK nativo de MSVC Debug cambiando solo el objeto y las
rutas de salida, y se verificó el PE con `tools/verify_pe.py`. El runner de
diagnóstico y su ensamblador se archivan con la evidencia. Los observadores
se ejecutan con el repositorio como directorio actual.

## Límites

La versión actual se ejecuta en el BSP, Ring 0, con páginas compartidas y
x87/SSE. El temporizador mantiene su devolución de IRQ independiente y no
elige un hilo. La siguiente dependencia es la espera con despertar de hilos
sobre eventos y plazos monotónicos, antes del desalojo por temporizador.
