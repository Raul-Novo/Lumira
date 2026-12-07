# Hito 11 · Desalojo por temporizador

El arranque normal habilita el desalojo periódico FIFO en el BSP y entra en
reposo con el APIC activo. El cambio de contexto aprovecha la continuación
ABI y conserva el frame de interrupción en la pila privada del hilo. Se
reconoce el vector antes del cambio. El siguiente tick puede ejecutar otro
hilo mientras la continuación anterior espera en su pila.

## Verificación

- El test arma el temporizador con IF=0 durante 35 ms. Comprueba que los
  hilos siguen sin entrar y que quedan iguales los contadores de entrega
  y de cambio involuntario.
- Dos hilos tienen datos distintos en registros enteros, XMM0, XMM15, MXCSR,
  control y pila x87. Ambos entran en un bucle MASM sin llamadas ni `HLT`.
  Tras haber ejecutado ambos, el BSP puede continuar sin ceder. Al salir
  del bucle, cada hilo verifica sus registros, RSP, IF, DF y CF.
- El BSP se bloquea hasta un plazo de HPET mientras ambos hilos siguen en el
  bucle. El tick lo devuelve a ejecución una vez vencido el plazo. Tras
  recoger a ambos hilos, el BSP vuelve a esperar, ahora con la cola vacía,
  y un tick lo despierta sin incrementar el contador de cambios.
- El smoke exige un mínimo de cuatro cambios involuntarios, los marcadores de
  máscara y plazo, y la restauración de los recursos de memoria.
- La suite hospedada comprueba conversión, propiedad exclusiva del contador,
  reutilización del modo periódico al esperar un plazo y vuelta a disparos
  únicos tras detenerlo. QEMU verifica el APIC y las pilas reales.

## Archivos y comandos

| Área | Archivos |
| --- | --- |
| Política FIFO | `include/lumira/scheduler.h`, `kernel/executive/scheduler.c` |
| APIC y servicio | `kernel/hal/x86_64/local_timer.c`, `kernel/time/timer.c` |
| Estado de CPU | `kernel/arch/x86_64/irq.asm`, `kernel/arch/x86_64/irq_state.asm` |
| Pruebas | `kernel/core/preemption_probe.c`, `kernel/arch/x86_64/preemption_state_probe.asm`, `tests/platform_clock_test.c`, `tools/Run-Qemu.ps1` |
| Contratos | [Desalojo](timer-preemption.md), [esperas](scheduler-waits.md), [temporizador](local-timer.md) |

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke -TimeoutSeconds 12
.\tools\Build.ps1 -Target analyze
.\tools\Test-Matrix.ps1 -IncludeIntel
llvm-readobj --unwind build/obj/msvc/Debug/irq.obj
llvm-readobj --unwind build/obj/msvc/Debug/preemption_state_probe.obj
llvm-objdump -d --x86-asm-syntax=intel build/obj/msvc/Debug/irq.obj
git diff --check
```

El servicio antes llamado `deadline` se trasladó a `timer` para dar a los
periodos y los plazos un contrato común de propiedad del APIC. La política
FIFO y la conversión de HPET conservan sus propias interfaces.

## Resultados del 24 de noviembre de 2026

| Toolchain | Configuración | Suites C de host | Pruebas de imagen | QEMU con 256 MiB | Cambios involuntarios en smoke |
| --- | --- | ---: | ---: | ---: | ---: |
| MSVC | Debug | 6 | 6 | 9 | 9 |
| MSVC | Release | 6 | 6 | 9 | 9 |
| clang-cl | Debug | 6 | 6 | 9 | 9 |
| clang-cl | Release | 6 | 6 | 9 | 9 |
| Intel ICX | Release | 6 | 6 | 9 | 9 |

Los 45 escenarios de 256 MiB y los dos smoke de MSVC Release con 128 y
512 MiB pasaron. También pasaron la validación PE32+ AMD64 sin imports,
el análisis estático y las pruebas hospedadas con ASan/UBSan. LLVM confirmó
el frame de interrupción en la metadata de unwind, `FXSAVE64`, `FXRSTOR64`
e `IRETQ` en el stub y el bucle del probe sin llamadas. Tanto `Default.png`
como la plantilla de variables UEFI conservaron su hash.

La imagen normal se observó con el trace `-d int` de QEMU. Entregó 151
interrupciones `0xe0` después de `LUMIRA:BOOT:OK` durante la ventana
observada de 1,5 s. En una segunda imagen aislada, LINK usó un objeto HAL
que escribía EOI después de llamar al planificador. La VM pasó las pruebas
previas y alcanzó `SCHEDULER:PREEMPT:MASKED:OK`. Se quedó girando al abrir
IF y no completó la fase de desalojo durante la observación. El observador
detuvo esa VM. El binario normal y el código versionado conservaron EOI
antes del callback.

## Siguiente dependencia

Arrancar procesadores secundarios con pilas y estado por CPU antes de abrir
las colas, asignadores y tablas a accesos concurrentes. El desalojo comprobado
se limita al BSP en Ring 0.
