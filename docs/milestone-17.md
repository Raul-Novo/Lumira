# Hito 17 · Desalojo por temporizador en cada CPU

Cada procesador mide su contador xAPIC frente al HPET y conserva su propia
frecuencia dividida. El HAL mantiene el callback, el estado y los ticks
por ID xAPIC. Las muestras HPET de calibración preservan el historial
monotónico del BSP. [Reloj y calibración](platform-clock.md)
· [Temporizador local](local-timer.md)

Un lote de AP puede solicitar un periodo. El AP arma su temporizador antes
de entrar en el primer hilo y lo detiene en la pila de reposo antes de
confirmar la recogida. En una IRQ, EOI precede al cambio de hilo y el
contexto de la interrupción permanece en la pila del hilo suspendido.
Si el periodo no cabe en el contador, el BSP recupera el lote con
`SCHEDULER_TIMER_UNAVAILABLE` y la cola permanece lista para reintentar.
[Desalojo por temporizador](timer-preemption.md)

## Verificación

- `tools/Test-Matrix.ps1 -IncludeIntel` completó 60 escenarios QEMU con MSVC,
  Clang e ICX. Las cinco variantes produjeron PE32+ sin imports. También
  pasaron clang-tidy y las suites hospedadas con ASan y UBSan.
- Cada AP ejecuta dos hilos que mantienen registros, estado x87/SSE y flags
  mientras giran sin ceder. El BSP comprueba ambos inicios antes de liberar
  los hilos y exige al menos dos cambios involuntarios en cada cola. En el
  escenario de 32 CPU, los 31 AP calibrados registraron 114 cambios
  involuntarios mientras ejecutaban 62 hilos de prueba.
- La prueba envía lotes por pares. Los contadores del BSP y los AP se
  mantienen separados. El BSP recoge los lotes, libera las pilas y
  comprueba la contabilidad de los asignadores.
- Una imagen experimental omitió el callback del AP 1 después de que su
  IRQ escribiera EOI. El lote quedó pendiente y el BSP agotó el plazo.
  La imagen normal arrancó con cuatro CPU y tres AP calibrados.

El temporizador del BSP sigue gestionando las esperas. Los AP usan afinidad
fija. El siguiente paso es incorporar esperas con plazo en las colas de AP
y despertar su CPU cuando se alcance el plazo.
