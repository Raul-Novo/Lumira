# Hito 15 · Hilos de kernel con afinidad a un AP

Cada procesador secundario registrado tiene una cola FIFO cooperativa y un
contexto de reposo propios. El BSP asigna los metadatos y las pilas con
guardas. `scheduler_drain_secondary` transfiere temporalmente una cola al AP
y espera a que este vuelva a su pila de reposo. `scheduler_reap` puede
entonces retirar los mapeos y devolver los recursos. La API comprueba la
identidad de la CPU al ceder.
[Planificador FIFO](cooperative-scheduler.md#colas-por-ap)

El BSP publica un comando y dirige una IPI en el vector `0xe3` al AP. El
handler escribe EOI. El AP ejecuta el comando después de volver de la IRQ
y publica el acuse en su pila de reposo. El BSP detiene el kernel si falta
el acuse, preservando los recursos potencialmente activos.
[IPI de despertar](interprocessor-interrupts.md#despertar-de-un-ap)

## Pruebas

- `tools/Test-Matrix.ps1 -IncludeIntel` completó 60 escenarios QEMU con MSVC,
  Clang e ICX. Las cinco variantes se verificaron como PE32+ sin imports.
  Pasaron también clang-format, clang-tidy y las suites hospedadas con ASan
  y UBSan.
- El smoke de QEMU comprueba la identidad xAPIC dentro de cada hilo, la pila
  privada con guardas, seis cesiones por hilo, el orden FIFO y la restauración
  de los GPR no volátiles, el control x87, XMM, MXCSR e IF. La prueba
  comprueba que el AP rechaza la cesión de una cola ajena y la liberación
  de un hilo activo.
- El BSP comprueba el terminal de los hilos, desmapea las pilas y compara
  la contabilidad de PMM, VMM, arena y heap. Repite el lote en el primer AP
  para probar la reutilización de su cola y buzón. Con 32 CPU terminaron
  64 hilos de prueba y se comprobaron 384 cesiones en 31 AP.
- En una imagen experimental de dos CPU se suprimió el acuse del AP 1 tras
  volver a su pila de reposo. El BSP agotó el plazo con
  `SMP:WORK:FAIL:TIMEOUT` antes de recoger los hilos o anunciar el arranque.
  La imagen normal se probó también con cuatro CPU.
- La prueba hospedada de xAPIC simula los registros y comprueba el vector
  unicast y el EOI sin ejecutar los callbacks de diagnóstico o de TLB.

Los lotes son síncronos y los AP cooperativos. El BSP conserva la
planificación con desalojo, las esperas y la administración de memoria.
La siguiente dependencia es separar el envío y la espera, manteniendo la
propiedad de las colas hasta que los AP confirmen el fin de su ejecución.
