# Hito 10 · Esperas de hilos y reposo con plazos

El Executive admite eventos de restablecimiento automático, esperas de evento
con plazo opcional y sueño hasta un plazo absoluto de HPET. Un hilo bloqueado
sale de la cola de ejecución. Cuando no hay hilos listos, el BSP arma el APIC
local en modo de disparo único y entra en reposo con una ventana de IRQ. La
IRQ retorna a la pila que entró en reposo y el planificador lee HPET antes de
dar por vencida una espera.

## Alcance de las pruebas

- Un evento retiene una señal aunque se señale dos veces. Tres hilos se
  bloquean en dos eventos. La señal despierta en orden FIFO a los hilos del
  evento elegido, y el destructor rechaza eventos con hilos encolados.
- Si se señaliza un evento tras vencer su espera, la llamada pendiente
  obtiene `SCHEDULER_TIMED_OUT` y la señal queda disponible para otro caller.
- El BSP deja el plazo más lejano primero en la lista. Otro hilo registra
  una espera de 20 ms. Al quedarse ambos bloqueados, el menor plazo despierta
  al hilo corto a tiempo para señalizar el evento del BSP. Se comprueba que
  las esperas no concluyen antes de su plazo y aumenta el contador de IRQs.
- El planificador devuelve `SCHEDULER_WOULD_DEADLOCK` al waiter más antiguo
  si todos están bloqueados sin plazo. La prueba incluye la salida del último
  hilo ejecutable sin señalizar su evento.
- Al final, los contadores de páginas y metadatos de PMM, VMM, arena y heap
  coinciden con los previos a las pruebas. Un evento puede destruirse tras
  despertar a un hilo incluso si ese hilo todavía no ha retomado su llamada.
- El test hospedado usa las mismas funciones de tiempo con sustitutos para
  HPET y APIC. Cubre redondeo, 32 bits, fallo de reloj, conflicto de propiedad
  del temporizador y despertar antes del plazo.

## Archivos y reproducción

| Área | Archivos principales |
| --- | --- |
| Eventos y esperas | `include/lumira/scheduler.h`, `kernel/executive/scheduler_wait.c`, `kernel/executive/scheduler_internal.h` |
| Despacho | `kernel/executive/scheduler.c` |
| Reposo | `kernel/time/deadline.c`, `kernel/hal/x86_64/local_timer.c`, `kernel/arch/x86_64/irq_state.asm` |
| Diagnósticos | `kernel/core/wait_probe.c`, `tests/platform_clock_test.c`, `tools/Run-Qemu.ps1` |
| Contratos | [Esperas](scheduler-waits.md), [planificador](cooperative-scheduler.md), [temporizador](local-timer.md) |

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke -TimeoutSeconds 12
.\tools\Build.ps1 -Target analyze
.\tools\Test-Matrix.ps1 -IncludeIntel
llvm-objdump -d --x86-asm-syntax=intel build/obj/msvc/Debug/irq_state.obj
git diff --check
```

El smoke exige `SCHEDULER:WAIT:FIFO:OK`, `SCHEDULER:WAIT:DEADLINE:OK`,
`SCHEDULER:WAIT:DEADLOCK:OK` y `SCHEDULER:WAIT:RECLAIMED:OK`, además de un
contador de IRQ de reposo superior a cero y la salida 33 de QEMU.

## Resultados del 24 de noviembre de 2026

| Toolchain | Configuración | Suites C de host | Pruebas de imagen | QEMU con 256 MiB |
| --- | --- | ---: | ---: | ---: |
| MSVC | Debug | 6 | 6 | 9 |
| MSVC | Release | 6 | 6 | 9 |
| clang-cl | Debug | 6 | 6 | 9 |
| clang-cl | Release | 6 | 6 | 9 |
| Intel ICX | Release | 6 | 6 | 9 |

Los 45 arranques de la tabla y los dos smoke adicionales de MSVC Release
con 128 y 512 MiB pasaron. Cada smoke de 256 MiB registró una IRQ de reposo en
la espera individual del BSP. La validación de PE32+ AMD64 sin imports, el
análisis estático y las suites hospedadas de ASan/UBSan pasaron. El fondo
`Default.png` y la plantilla de variables UEFI conservaron sus hashes.

En una imagen aislada se recompiló `scheduler_wait.c` para elegir el primer
plazo encolado aunque hubiera otro anterior. El arranque alcanzó
`SCHEDULER:WAIT:FIFO:OK`, emitió `SCHEDULER:WAIT:FAIL` y se detuvo sin emitir
`LUMIRA:BOOT:OK`. El observador de la imagen normal comprobó
`SCHEDULER:READY` y `LUMIRA:BOOT:OK` sin entrar en las pruebas de espera.

clang-tidy detectó includes transitivos en el probe y conversiones implícitas
de `int` a `bool` en cuatro comprobaciones hospedadas. Se añadieron includes
directos y comprobaciones booleanas explícitas. El análisis posterior pasó.

## Límites

Las esperas y los eventos operan en el BSP y en contexto de hilo. Con un hilo
activo, el vencimiento se observa en puntos cooperativos. Señalizar desde
IRQ y ejecutar hilos en varios procesadores quedan pendientes. La siguiente
dependencia es transferir el control desde un frame de interrupción sin
perder el estado íntegro del hilo interrumpido.
