# Hito 16 · Lotes asíncronos en procesadores secundarios

El BSP puede publicar una cola de trabajo por AP con
`scheduler_submit_secondary`. Recibe un token único que identifica la
propiedad de la cola hasta que `scheduler_collect_secondary` adquiere el
acuse. La espera opcional conserva el estado de IF del llamador. El BSP
puede enviar varios lotes a AP distintos y avanzar mientras se ejecutan.
[Contrato del planificador](cooperative-scheduler.md#colas-por-ap)

Mientras haya un lote en vuelo, el BSP recibe `SCHEDULER_IN_USE` si intenta
agregar, consultar o recoger hilos en esa cola. El AP lee su propia cola.
Los tokens cruzados entre colas y los tokens consumidos se rechazan. Cada AP
confirma el lote desde la pila de reposo una vez que deja de usar las pilas
de trabajo. [Buzón de trabajo](interprocessor-interrupts.md#despertar-de-un-ap)

## Verificación

- `tools/Test-Matrix.ps1 -IncludeIntel` completó 60 escenarios QEMU con MSVC,
  Clang e ICX. Las cinco variantes generaron PE32+ sin imports. También
  pasaron clang-format, clang-tidy y las suites hospedadas con ASan y UBSan.
- El smoke mantiene hasta dos hilos de AP ejecutándose sobre pilas con
  guardas. Cada hilo llena su TLB leyendo un alias y avisa al BSP. Con ambos
  hilos activos, el BSP comprueba los rechazos de propiedad y retira el
  mapeo. Todos los AP del sistema confirman la invalidación. La prueba de
  32 CPU recibió 31 acuses mientras los dos hilos seguían activos.
- El BSP vuelve a mapear el alias con otra página física y modifica el
  contenido de la página anterior. Los hilos leen el valor de la página
  nueva. El BSP recoge los lotes en orden inverso al envío y comprueba que
  la contabilidad de PMM, VMM, arena y heap vuelve al punto inicial.
- En una imagen experimental, el AP 1 conservó la traducción anterior y
  leyó `0xfeed16deadbeef00` al omitir `INVLPG` para ese alias. En otra imagen,
  omitir su acuse de trabajo provocó `SMP:WORK:FAIL:TIMEOUT`. En ambos
  casos, el BSP recogió el lote del AP 2 y conservó los recursos del AP 1.
- La imagen normal de cuatro CPU registró las colas y alcanzó el reposo
  con el temporizador del BSP activo.

Los hilos de AP siguen siendo cooperativos y conservan afinidad fija.
El BSP conserva la asignación y liberación de memoria. La siguiente
dependencia es el temporizador local de los AP y su integración en el
desalojo por CPU.
