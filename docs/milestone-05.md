# Hito 5 — Regiones virtuales con páginas de guarda

Verificación en Windows el **24 de noviembre de 2026** con QEMU TCG/Q35, un
vCPU x86-64, OVMF y Limine 12.9.6. El arranque sigue usando un kernel PE32+
freestanding con ABI Microsoft x64 y una compilación principal MSVC/NMAKE.

El kernel abre una arena de 64 MiB después de activar sus tablas de páginas.
Cada petición recibe páginas de datos RW/NX puestas a cero y dos páginas de
guarda ausentes. Un identificador con propietario y generación vincula la
liberación a la asignación original durante la vida de la arena. Los registros
privados crecen por demanda y las páginas que quedan vacías vuelven al PMM.
El [contrato de la arena](virtual-regions.md) describe los errores y la propiedad.

## Verificación

| Toolchain | Configuración | PE32+ sin imports y pruebas hospedadas | QEMU a 256 MiB |
| --- | --- | --- | --- |
| MSVC | Debug | PASS | 9 de 9 |
| MSVC | Release | PASS | 9 de 9 |
| clang-cl | Debug | PASS | 9 de 9 |
| clang-cl | Release | PASS | 9 de 9 |
| Intel ICX | Release | PASS | 9 de 9 |

También pasan los arranques MSVC Release a 128 y 512 MiB. El total es de
**47 escenarios QEMU**. clang-format y clang-tidy pasan sobre el código propio.
ASan y UBSan pasan sobre las suites hospedadas de memoria.

Cada variante ejecuta las cuatro suites C hospedadas, seis pruebas Python de
imagen y nueve escenarios QEMU a 256 MiB. La prueba de regiones se incorpora al
ejecutable C de memoria virtual y usa el código real del kernel. Incluye 5000
operaciones contra un modelo de ocupación independiente, agotamiento virtual,
liberaciones incorrectas, reutilización con borrado, más de una página de
registros y agotamiento físico al asignar el handle, los registros, los datos o
las tablas. La asignación que cruza un límite de tabla también prueba la reversión
después de que parte del backing ya se haya mapeado.

Los nueve escenarios cubren arranque, `#UD`, fallo de página cero, `#DF`,
escritura en una página RO, ejecución NX, acceso tras unmap y ambos extremos de
una región. Todas las VMs de prueba escriben, verifican y liberan 120 regiones.
La prueba exige que el PMM recupere su saldo previo y que solo quede la página
del handle de la arena. Los escenarios de guarda comprueban un `#PF` real de
página ausente con error 0 y dirección exacta en CR2. En MSVC Debug las direcciones
observadas fueron `0xffffc10000000ff8` y `0xffffc10000003000`.

El primer enlace Debug encontró una dependencia no resuelta de `__chkstk` en la
prueba de 120 regiones. El registro de esa prueba pasó a almacenamiento estático
propiedad del BSP. `llvm-readobj` muestra 424 bytes de reserva de pila para
`test_regions` en el objeto MSVC Debug corregido. El listado de símbolos externos
ya carece de `__chkstk` y el kernel conserva cero imports.

## Cambios y reproducción

- `include/lumira/vm_arena.h`, `kernel/mm/vm_arena.c` y
  `kernel/core/arena_startup.c` implementan la arena y sus diagnósticos.
- `tests/vm_arena_test.c` y su cabecera integran las pruebas con `vmm_test`.
- Boot, core, `Makefile`, runner QEMU, generador de imagen y script de sanitizers
  incorporan las nuevas pruebas. README y los contratos de desarrollo, memoria
  virtual y arquitectura reflejan la implementación.

Comandos ejecutados desde la raíz:

```powershell
.\tools\Build.ps1 -Target test
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Test-Matrix.ps1 -IncludeIntel
.\tools\Build.ps1 -Target test -Toolchain intel -Configuration Release
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 128 -Smoke
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 512 -Smoke
llvm-readobj --unwind build/obj/msvc/Debug/arena_startup.obj
llvm-nm --undefined-only build/obj/msvc/Debug/arena_startup.obj
git diff --check
```

La primera ejecución de la matriz completó los escenarios QEMU de MSVC y
clang-cl. clang-tidy detuvo la ejecución al señalar la complejidad de la prueba
hospedada del modelo. Después de dividir esa función se recompiló y ejecutó
`vmm_test.exe` en esas cuatro variantes con sus flags de NMAKE. Se completaron
el análisis, los sanitizers, los dos arranques de RAM adicional y la variante
Intel. La corrección afectó únicamente a la prueba de host.

La arena funciona en el BSP con operaciones serializadas. Las guardas se aplican
al intervalo virtual de la arena. Las pilas estáticas y el mapeo directo conservan
sus contratos. La siguiente dependencia es un heap de objetos que comparta páginas
para asignaciones pequeñas y devuelva regiones completas al quedar vacías.
