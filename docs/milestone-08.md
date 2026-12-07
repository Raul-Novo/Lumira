# Hito 8 — Tiempo monotónico y calibración del APIC local

El kernel descubre HPET mediante RSDP y XSDT, y mapea el dispositivo con UC
fuerte después de cambiar CR3. Una lectura coherente del contador de 64 bits
permite consultar nanosegundos desde la inicialización del reloj. El APIC local
se calibra contra esa fuente con tres medidas, una espera acotada y una
comprobación de dispersión. [Contrato del reloj](platform-clock.md)

## Verificación

El 24 de noviembre de 2026 pasaron seis suites hospedadas C y seis pruebas de
imagen en cada configuración. Los nueve escenarios QEMU a 256 MiB pasaron en
las cinco variantes. Los dos smoke adicionales a 128 y 512 MiB elevan el total
de la matriz a 47. Las cinco imágenes conservaron PE32+ sin imports. También
pasaron clang-format, clang-tidy y las suites con ASan y UBSan.

| Variante | Frecuencia xAPIC tras divisor (Hz) | Duración de ocho ticks (ns) |
| --- | ---: | ---: |
| MSVC Debug | 62 499 400 | 80 238 300 |
| MSVC Release | 62 501 299 | 80 350 600 |
| clang-cl Debug | 62 500 960 | 81 493 100 |
| clang-cl Release | 62 500 237 | 80 892 300 |
| Intel ICX Release | 62 501 562 | 80 370 100 |

La suite hospedada usa punteros ACPI físicos por encima de 4 GiB y comprueba
truncamiento, checksums, longitudes, desbordamiento y duplicación del bloque
primario. Comprueba también redondeo, límites de los registros del temporizador
y lecturas HPET fallidas o regresivas. Los tests de arranque comprueban la
conversión de la dirección RSDP del protocolo Limine y preservación de las
salidas en error.

QEMU usa el HPET descrito por el firmware en `0xfed00000`. El dispositivo
declara un período de 10 000 000 fs. El APIC local midió aproximadamente
62,5 MHz tras su divisor por 16. El smoke usa la frecuencia calculada para
programar ocho períodos nominales de 10 ms y verifica tanto `IRETQ` como la
duración total medida en HPET. Las excepciones terminales de los demás
escenarios siguen comprobando el diagnóstico de CPU anterior.

El arranque normal alcanza `CLOCK:READY` con el xAPIC enmascarado. En una VM
Q35 con `hpet=off`, el lector devolvió `ACPI_NOT_FOUND`. El kernel emitió el
diagnóstico y se detuvo antes de anunciar `LUMIRA:BOOT:OK`. El observador
terminó esa VM al vencer el timeout de prueba.

## Archivos y comandos

- `kernel/boot/acpi.c` y `include/lumira/acpi.h` validan las tablas y devuelven
  el descriptor de HPET. Limine y `BootInfo` incorporan la dirección de RSDP.
- `kernel/hal/x86_64/hpet.c` controla el contador. `kernel/time/clock.c` y
  `clock_math.c` implementan la época local y las conversiones enteras.
- `kernel/core/clock_startup.c`, `device_startup.c`, `timer_startup.c` y el HAL
  del APIC integran la lectura acotada, el mapeo y la calibración.
- `tests/platform_clock_test.c`, `Makefile` y los scripts de prueba añaden la
  suite hospedada, la cobertura ASan/UBSan y los criterios de QEMU.

Desde la raíz del repositorio se ejecutaron estos comandos:

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -Smoke -TimeoutSeconds 12
.\tools\Build.ps1 -Target analyze
.\tools\Build.ps1 -Target sanitizers -Toolchain clang
.\tools\Test-Matrix.ps1 -IncludeIntel
.\build\temp\Observe-NormalClockBoot.ps1 -Variant msvc/Debug
.\build\temp\Probe-NoHpet.ps1 -Variant msvc/Debug -Smoke -TimeoutSeconds 8
git diff --check
```

Los dos observadores se archivan junto a los logs. El segundo debe terminar con
timeout después de emitir `CLOCK:ACPI:FAIL=0x0000000000000005`.

Clang-tidy señaló una dependencia de cabecera implícita y una multiplicación
que ensanchaba el resultado después de operar. Se incluyó la cabecera que define
`BootInfo` y se calculó la duración nominal en 64 bits antes de aplicar el margen.

## Alcance

Se exige un HPET primario de 64 bits y xAPIC en el BSP. La salida se expresa en
tiempo monotónico de la VM. La siguiente dependencia es la sincronización local
y la conmutación de contexto antes del scheduler.
