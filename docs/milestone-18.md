# Hito 18 · Esperas con plazo en procesadores secundarios

Los hilos de kernel pueden esperar un plazo absoluto de HPET en su propia
CPU. Cada CPU mantiene un historial independiente de lecturas monotónicas
con un origen común. Los eventos siguen siendo locales al BSP.
[Reloj](platform-clock.md) · [Contrato de esperas](scheduler-waits.md)

Cuando la cola de un AP se queda sin hilos listos, el dispatcher usa su
pila de reposo y espera el menor plazo pendiente. Con un lote cooperativo,
programa un disparo único del xAPIC. Con desalojo activo, espera el tick
periódico. Cada retorno de IRQ da paso a una nueva comprobación en HPET.
El AP conserva la propiedad del lote hasta que terminan sus hilos y la cola
de esperas queda vacía.

## Verificación

- `tools/Test-Matrix.ps1 -IncludeIntel` pasó los 60 escenarios QEMU con MSVC,
  Clang e ICX. También pasaron clang-tidy y las suites hospedadas con ASan y UBSan.
- En la prueba de 32 CPU, los 31 AP completaron dos lotes de dos esperas.
  Cada AP registró dos IRQ de disparo único y ocho ticks periódicos.
  Los 124 hilos despertaron en orden de plazo, conservaron IF al reanudar
  y sus pilas volvieron al asignador.
- Una imagen experimental omitió el disparo único del AP 1. El BSP agotó
  el plazo de recogida con `SMP:WORK:FAIL:TIMEOUT`. La imagen normal
  arrancó con cuatro CPU.
