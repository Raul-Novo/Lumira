# Hito 6 — Heap del kernel

El core crea un heap sobre la arena virtual activa. Las peticiones de hasta
2048 bytes se atienden en páginas compartidas y las mayores ocupan regiones
dedicadas. La API entrega memoria alineada a 16 bytes y puesta a cero. Los
metadatos viven aparte, de modo que el heap puede validar una liberación antes
de tocar el contenido del bloque. Devuelve las regiones de datos y de registros
al quedar vacías. [Contrato del heap](kernel-heap.md)

## Pruebas

El 24 de noviembre de 2026 pasaron cinco variantes del kernel PE32+ sin imports.

| Variante | Suites C | Pruebas Python | Escenarios QEMU a 256 MiB |
| --- | --- | --- | --- |
| MSVC Debug | 5 de 5 | 6 de 6 | 9 de 9 |
| MSVC Release | 5 de 5 | 6 de 6 | 9 de 9 |
| clang-cl Debug | 5 de 5 | 6 de 6 | 9 de 9 |
| clang-cl Release | 5 de 5 | 6 de 6 | 9 de 9 |
| Intel ICX Release | 5 de 5 | 6 de 6 | 9 de 9 |

Los arranques MSVC Release a 128 y 512 MiB suman **47 escenarios de matriz**.
También pasaron clang-format, clang-tidy y las suites de memoria con ASan/UBSan.
Un arranque adicional ejecutó la imagen normal MSVC Debug sin parámetro de
autoprueba. El observador de consola registró `HEAP:READY` y `LUMIRA:BOOT:OK`
y cerró la VM tras comprobar que seguía viva sin emitir marcadores de autoprueba.

La prueba de arranque asigna 300 bloques pequeños mientras conserva el vector de
punteros en otro bloque del propio heap. Verifica el contenido de cada bloque,
rechaza una dirección interior y una doble liberación, comprueba que el bloque
reutilizado vuelva a cero y devuelve todo el almacenamiento de la prueba. Una
segunda asignación de 8193 bytes verifica permisos y guardas de la región en las
tablas activas y comprueba que el mapping desaparece al liberarla. Los cambios en
el PMM y la arena se comparan con el estado previo a las dos pruebas.

La suite hospedada comprueba clases de tamaño, alineación, crecimiento y
devolución de páginas de registros, llamadas a otro heap, overflow y 5000
operaciones con un modelo de bloques vivos. El backing de host permite fallar la
creación del handle, la reserva de metadatos y la reserva de datos. En QEMU se
ejecuta sobre el backing real y el runner exige `HEAP:SELFTEST:OK` y `HEAP:READY`
además de las comprobaciones de arranque anteriores.

La integración con `nmake analyze` detectó una conversión implícita del buffer
de prueba a vector de punteros y una búsqueda con un nivel extra de anidación.
La primera quedó tipada explícitamente y la búsqueda corta antes de recorrer las
páginas para bloques grandes. Las pruebas hospedadas usan bucles de relleno
acotados para los patrones, de acuerdo con la política de análisis del repositorio.

## Archivos y reproducción

- `include/lumira/heap.h` y `kernel/mm/heap.c` contienen la interfaz y el asignador.
- `kernel/core/heap_startup.c`, `arena_startup.c` y `startup.h` integran el ciclo
  de arranque y las pruebas sobre la arquitectura real.
- `tests/heap_test.c`, `Makefile`, `tools/Run-Qemu.ps1` y
  `tools/Test-MemorySanitizers.ps1` integran las suites y la verificación.
- Los contratos en `docs/` y el README describen el estado y la secuencia de inicio.

Desde la raíz del proyecto:

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke
.\tools\Build.ps1 -Target test
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Test-Matrix.ps1 -IncludeIntel
.\build\temp\Observe-NormalBoot.ps1 -Variant msvc/Debug
git diff --check
```

El observador adicional es una copia del runner adaptada para ejecutar QEMU sin
ventana y esperar los marcadores por puerto serie. Está incluido con los logs
del hito y debe ejecutarse con la raíz del repositorio como directorio actual.

## Límites y siguiente dependencia

El heap sigue limitado al BSP y usa operaciones serializadas con IF=0. Las
guardas de las páginas compartidas no detectan accesos entre dos bloques de la
misma página. Los punteros se pueden reutilizar. Las asignaciones no se pueden
acceder tras liberar, incluso cuando ese número de dirección vuelve a ser válido.
La siguiente etapa es una ruta de interrupción externa que pueda devolver el
control al código interrumpido, verificada con un temporizador en QEMU.
