# Desarrollo, herramientas y excepciones de estilo

## Entorno reproducible

Trabajar desde la raíz en PowerShell 7. `tools/Enter-Environment.ps1` localiza Visual
Studio con vswhere e importa Developer PowerShell para x64. Reutiliza una sesión
x64 ya activada para evitar duplicar PATH y superar el límite de línea de `cmd`.
`tools/Build.ps1` entra en la raíz, llama a NMAKE y conserva el log y su exit code.
No se usa GNU Make, CMake ni Ninja para construir el kernel.

Python se invoca siempre con `conda run --no-capture-output -n osdev python -B`.
El entorno observado contiene Python 3.13.18. El atlas de Inter y su prueba
visual requieren Pillow 12.3.0. El manifiesto fija el hash del wheel para
CPython 3.13 x64 en Windows. Para preparar el entorno en otra máquina,
ejecutar estos comandos desde la raíz.

```powershell
conda create -n osdev python=3.13
conda run --no-capture-output -n osdev python -m pip install --only-binary=:all: --require-hashes -r tools/requirements-font.txt
```

Reproducir toda la imagen bit a bit requeriría fijar además los paquetes Conda,
las cadenas de herramientas y los timestamps.

Versiones comprobadas el 12-11-2026:

| Herramienta | Versión observada |
| --- | --- |
| cl / link / ml64 | Toolset 14.51.36231; cl 19.51.36260 x64 |
| clang / clang-cl / clang-format / clang-tidy | LLVM 23.1.3 |
| Intel icx / icx-cl | oneAPI 2026.0.0, build 20260331 |
| Python osdev | 3.13.18 |
| QEMU | 11.1.0, build `v11.1.0-12130-ge470268ff4` |
| Limine | 12.9.6, checksum fijado |

Las variantes tienen árboles independientes `<toolchain>/<config>`. Intel mantiene
el nombre `lumira.exe` dentro de su árbol separado para usar el mismo contrato de
imagen, en vez del sufijo sugerido por la guía para binarios en un único directorio.
MSVC sigue siendo la referencia oficial. `Test-Matrix.ps1 -IncludeIntel` detecta
fabricante y disponibilidad; informa explícitamente si no puede ofrecer Intel.

## C23 y freestanding

`/std:clatest` no implica C23 completo. Una prueba aislada en
`build/temp/c23_probe.c` confirmó que este MSVC necesita `<stdbool.h>` para `bool`.
Se usa esa cabecera de compatibilidad, manteniendo código válido en C23. Se han
compilado los módulos reales con `static_assert`, inicializadores designados,
atributos `[[nodiscard]]`/`[[noreturn]]`, `stdint.h` y alineación comprobada.
Clang e ICX se invocan expresamente en C23. No se redefine `__STDC_VERSION__`.

Las unidades del kernel usan `-ffreestanding` en Clang y `/Qfreestanding` en ICX;
los tests hospedados conservan el modo hosted. El bitmap de PMM reveló que ICX
insertaba `_intel_fast_memset` en una optimización de bucle. Se comprobó con
`llvm-nm` una compilación aislada y se aplicó la
[opción oficial de Intel](https://www.intel.com/content/www/us/en/docs/dpcpp-cpp-compiler/developer-guide-reference/2026-0/ffreestanding-qfreestanding.html)
en vez de añadir su runtime al kernel. MSVC mantiene `/Zl /NODEFAULTLIB` y las
primitivas MASM propias. El enlace y la verificación PE siguen rechazando
dependencias no implementadas e imports.

Excepciones al ámbito hospedado Windows de `GUIA_ESTILO_C23.md`, propiedad del
módulo de arranque y revisables al introducir memoria/seguridad:

- `/NODEFAULTLIB /Zl`: no CRT ni Windows dentro del kernel.
- `/GS-`: aún no existe un contrato propio para cookie/handler de stack protector.
  El hito solo procesa respuestas del cargador confiable, valida tamaños y usa
  buffers acotados. Debe resolverse antes de aceptar entrada no confiable o drivers.
  No se presenta como endurecimiento de producción.
- `/FIXED /DYNAMICBASE:NO`: carga alta fija comprobada; relocations y KASLR pendientes.
- Sin CFG/CET, SEH runtime, guardas en las pilas estáticas, stack probing propio ni sanitizers dentro
  del kernel. No se habilitan flags que exijan servicios inexistentes. Una referencia
  no resuelta a `__chkstk` hace fallar el enlace, no se oculta con un stub.
- `lumira_entry` es una frontera terminal de unwind; no posee caller Microsoft.
  Las rutinas I/O y memoria MASM son leaf y respetan no volátiles. La carga de
  tablas y los stubs de excepciones llevan metadata propia; ver
  [contrato CPU](cpu-contract.md). No existe todavía un unwinder del kernel.
- Se incluyen únicamente headers de tipos; ninguna API hospedada en el kernel.
  Los tests del host sí usan UCRT y sus variantes `_s` cuando corresponden.

No se han modificado las reglas de `.clang-format`. `.clangd`
apunta a la base de análisis generada por `nmake analyze`. Los headers de terceros
se analizan como system headers y no se reformatean. El análisis usa Clang C23,
target `x86_64-pc-windows-msvc` y extensiones MSVC en una compilation database
explícita; no intenta hacer pasar `cl.exe` por Clang ni atribuir sus resultados
al analizador estático de MSVC. clang-tidy puede informar de diagnósticos suprimidos
en headers del SDK; los diagnósticos del código propio son errores.

LLVM 23.1.3 aplica `DefaultCase`, no `StructCase`, a tags de estructuras incompletas.
Se reprodujo con `typedef struct ProbeObject ProbeObject;`: la configuración
original exigía `probe_object` aunque la guía exige tipos CamelCase y opacos.
El hito 3 fija `DefaultCase: CamelCase` y conserva reglas explícitas lower_case
para funciones, parámetros, variables, miembros y namespaces. No desactiva checks.
`tools/Test-Style.ps1` verifica un caso válido y siete casos inválidos (tag opaco,
struct completo, función, parámetro, variable local/global y miembro) antes del
análisis. Las etiquetas de C no están cubiertas por este check de LLVM.
Ver [opciones de naming](https://clang.llvm.org/extra/clang-tidy/checks/readability/identifier-naming.html).

MSVC emite listados con `/FA /Fa`. clang-cl también emite sintaxis Intel. ICX
necesitó `/clang:-masm=intel`: su `/FA` aislado producía sintaxis AT&T. Un listado
con símbolos/debug no se declara automáticamente reensamblable por MASM.

## Pruebas y fallos

`nmake test` ejecuta, en orden:

1. Compilación de kernel y verificación PE sin imports.
2. Preparación de dependencias, imagen y recursos verificados.
3. Tests C de boot: respuestas ausentes, firmware incorrecto, mapas vacíos,
   límite de entradas, overflow, solapamientos, alineación, framebuffer inválido,
   salida intacta en error, selección exacta de comandos de prueba y topologías
   MP válidas y rechazadas.
4. Test de PMM con el mismo objeto freestanding enlazado en el kernel.
5. Tests de VMM, arena virtual y layout PE con objetos freestanding y hooks
   privilegiados sustituidos únicamente en host. Incluyen rollback y modelos independientes.
6. Test del heap con backing hospedado e inyección de fallos en la arena.
7. Test del lector ACPI, las conversiones de tiempo, los errores del reloj y
   los límites del contador del APIC con dispositivos sustituidos en host.
8. Test de las instrucciones MASM de copia/relleno con símbolos renombrados solo
   para evitar colisiones con UCRT; tamaños cero, rangos, desalineación y sentinelas.
9. Lectura independiente de CRC GPT, FAT duplicada, cadenas de clusters, LFN y
   contenido de kernel/cargador; corrupciones PE, rechazo de datos constantes
   escribibles/ejecutables y restricción del destino.
10. QEMU TCG/Q35, 256 MiB, sin red. El smoke exige los marcadores del reloj y
    del APIC local, al menos ocho ticks, el tiempo transcurrido en HPET,
    conmutación de hilos, esperas de eventos, plazos, IRQ de reposo, desalojo
    por tick y salida 33. También exige un `INT3` recuperado en el BSP y en
    cada AP. El kernel valida el estado de CPU restaurado antes de emitir
    cada marcador. El smoke también exige seis casos de entrada y salida Ring 3,
    al menos un desalojo real de un hilo de usuario, su reanudación y una salida
    controlada por gate y por fallo de página. Exige restaurar el CR3 del kernel
    y reclamar las páginas. Timeout es fallo.
    Desde el hito 35 exige también coexistencia de instancias PE32+, recogida
    de salidas y fallos, rechazo de IDs cerrados y reintento tras agotar una
    arena de prueba. [Ciclo de vida de procesos](milestone-35.md)
    [Diagnóstico Ring 3](milestone-30.md) · [Planificación Ring 3](milestone-31.md)
11. Cuatro VMs independientes inducen `#UD`, `#PF`, `#DF` y `#BP` sin
    controlador. Cada una exige el vector esperado, error cero, validaciones
    internas de frame y salida 35. El doble fallo también
    debe ejecutarse en el intervalo de su pila IST. La inyección de NMI y
    machine check queda pendiente.
12. Tres VMs adicionales inducen `#PF` por escritura RO, ejecución NX y lectura
    tras unmap; errores 3, 17 y 0, CR2/RIP exactos y salida 35.
13. Dos VMs leen las guardas inferior y superior de una región. Cada una exige
    `#PF` de página ausente, CR2/RIP esperados y salida 35.
14. Dos smoke adicionales usan dos y cuatro CPU. Se exigen la topología exacta,
    el encuentro de todos los AP y una dirección de pila y tablas distinta
    para cada uno. También se exigen dos retornos de IPI por AP y el total de
    respuestas recibido por el BSP. La matriz añade ocho CPU y un doble fallo
    del BSP con cuatro CPU.

El hito 3 añade el test hospedado de PMM: modelo independiente con 30000 operaciones,
agotamiento, doble liberación, mapas dispersos, direcciones físicas superiores a
4 GiB, límites de words y metadatos de varias páginas. El test de boot también
comprueba la copia normalizada y sus errores sin modificar salidas. Cada VM de
prueba asigna, escribe, verifica y libera 128 páginas mediante HHDM y exige
`PMM:SELFTEST:OK` y `PMM:READY` además de los markers anteriores.

La matriz añade smoke tests MSVC Release con 128 y 512 MiB. El intento adicional
con 64 MiB llegó a un panic de Limine (`High memory allocator: Out of memory`),
sin alcanzar la entrada del kernel. El runner lo rechazó por timeout; se conserva
el log y no se incorpora ese tamaño como requisito de la matriz soportada.

El hito 4 añade 10000 operaciones contra un modelo de mappings, decodificación
independiente de PTEs, rollback ante agotamiento en cada nivel y orden de flush
antes de reutilizar tablas. QEMU cambia CR3, comprueba permisos de la imagen,
retira el acceso a boot y verifica remapeo con lectura/escritura real. Los markers
`VMM:PERMISSIONS:OK`, `VMM:SELFTEST:OK` y `VMM:READY` son obligatorios en cada test.

El hito 5 añade una arena virtual con guardas. Cada VM de prueba verifica las
120 regiones y su reutilización, y el runner exige `ARENA:SELFTEST:OK` y
`ARENA:READY`. El primer enlace Debug detectó `__chkstk` al alojar el registro
de la prueba en la pila. El registro vive ahora en almacenamiento estático de
diagnóstico, de uso exclusivo de la prueba de arranque en el BSP.

El hito 6 añade el heap y exige `HEAP:SELFTEST:OK` y `HEAP:READY` en cada VM de
prueba. Comprueba asignaciones pequeñas compartidas, recuperación de memoria,
borrado al reutilizar y los mappings de una región grande.

El hito 7 incorpora hojas de MMIO UC fuerte y la ruta de retorno del vector
periódico `0xe0`. Los tests hospedados comprueban la codificación PAT y el
smoke activa ocho esperas. Cada espera verifica el tick y el estado preservado.
Los escenarios de excepción conservan IF=0 y exigen el diagnóstico previo.

El hito 8 obtiene HPET mediante ACPI, calibra el APIC local y usa intervalos
nominales de 10 ms en QEMU. Las pruebas de host controlan las lecturas del
contador para comprobar el rechazo de lecturas regresivas y fallos del dispositivo.

El hito 9 comprueba dos contextos reales con pilas independientes en QEMU. Exige
guarda de IF anidada, fallo transaccional al crear un hilo, alternancia FIFO,
restauración de registros y devolución de memoria al recoger las pilas.

El hito 10 comprueba retención y consumo de señales, despertar FIFO, plazos
absolutos, precedencia de la expiración, recuperación de esperas indefinidas
sin productor y devolución de recursos. El runner exige que una IRQ real
despierte al BSP sin hilos ejecutables. El test hospedado de reloj comprueba
la liberación del temporizador tras despertar temprano y el límite de 32 bits
de cada tramo.

El hito 11 crea dos hilos que giran sin ceder y permite que el APIC local
alterne su ejecución. El smoke comprueba registros, estado x87/SSE, flags,
protección de IF y plazos tanto con hilos activos como en reposo. Requiere
`SCHEDULER:PREEMPT:OK` y al menos cuatro cambios involuntarios. El test
hospedado también comprueba la propiedad y liberación de la fuente periódica.

El hito 12 amplía el arranque con Limine MP, pilas con guardas y tablas por AP.
El test de arena compara con su estado inicial porque las regiones de AP se
reservan antes de activar la raíz. La suite hospedada de boot incluye la topología en
ASan y UBSan. Los escenarios de QEMU comprueban el cambio de CR3 de cada AP,
la lectura de sus tablas y la publicación del resultado antes del arranque.

El hito 13 configura el APIC de cada CPU y exige dos viajes de ida y vuelta
por AP. Las pruebas hospedadas simulan los registros para verificar el ICR
ocupado, los destinos inválidos, la orden unicast y el EOI antes del callback.
QEMU comprueba la entrega, el contexto x87/SSE de retorno y la segunda ronda.

El hito 14 añade invalidación TLB remota en el vector `0xe2`. Cada prueba de
arranque instrumentada comprueba dos lecturas por AP del mismo alias antes y
después del remapeo. Exige cinco acuses de invalidación por AP, además de los
marcadores de vigencia y liberación de memoria. La matriz incluye el límite
de 32 CPU con 512 MiB. La suite de VMM comprueba publicación de las nuevas
PTE, conservación A/D y propiedad de las tablas hasta el acuse.

El hito 15 exige que los IDs de las colas de AP coincidan con los procesadores
secundarios que completaron el encuentro. Cada AP ejecuta dos hilos de prueba
con seis cesiones y verificación de contexto y afinidad. Se repite el lote en
el primer AP para comprobar el buzón reutilizado. El smoke exige que todas
las pilas se devuelvan sin desajustes de PMM, VMM, arena o heap.

El hito 16 mantiene hasta dos hilos de AP sobre sus pilas mientras el BSP
remapea un alias. El smoke verifica que todos los AP confirman la invalidación
antes de que los hilos lean el nuevo valor, que el BSP respeta la propiedad
de cada cola y que los lotes se recogen en orden inverso al envío.

El hito 17 exige una frecuencia calibrada para cada AP y, en el smoke, al
menos dos cambios involuntarios en cada cola. Los hilos de la prueba giran
sin ceder y conservan los registros y flags tras las IRQ. Se comprueba que
un periodo fuera de rango devuelve los hilos en estado listo y que los
ticks de AP quedan fuera del contador del BSP.

El hito 18 prueba dos esperas con plazos distintos en cada AP. El smoke
exige al menos dos IRQ de disparo único y dos ticks periódicos por AP.
En ambos modos, el hilo del plazo corto despierta primero y el BSP recupera
las pilas después de recoger el lote. La prueba hospedada comprueba que
cada CPU conserva su historial de HPET.

El hito 19 exige `FRAMEBUFFER:READY` después de activar las tablas propias.
A partir del hito 20, la captura de la imagen normal también exige
`DESKTOP:READY` y prueba el lanzador, la apertura, el arrastre y el cierre
por QMP. Para repetirla con MSVC Debug y cuatro CPU, ejecutar desde la raíz:

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -WithoutWallpaper
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900 -ReducedMotion
```

La prueba compara píxeles de quince estados. Guarda la ventana Pantalla movida,
el control de movimiento activado y la búsqueda con tilde como PNG en
`build/reports/msvc/Debug/`. Los PPM intermedios quedan en el
directorio temporal de la VM. Las pruebas hospedadas cubren FADT, bytes de
teclado y ratón, recorte, presentación, límites de arrastre y recuperación
de una presentación rechazada. La matriz captura con el fondo oficial y
con una imagen desechable que omite el módulo. En la primera compara píxeles
con el BGR empaquetado y verifica el recorte y la restauración al arrastrar.
El modo 1600 × 900 usa la resolución de las capturas de la maqueta. Cada
perfil compara 148 muestras de composición y los píxeles de diez rótulos
Inter, incluidos la consulta acentuada, el mensaje sin resultados y la resolución.
Desde el hito 25 la prueba espera la última presentación de cada apertura y
exige un fotograma intermedio para cada transición normal. El cuarto perfil
arranca con movimiento reducido a 1600 × 900 y exige aperturas inmediatas.
[Transiciones](milestone-25.md)
Desde el hito 26, QMP espera que el escritorio quede bloqueado antes de
inyectar entrada. La prueba exige un despertar de evento y recepción de
teclado y ratón desde IRQ, además de los efectos visibles de cada gesto.
[Entrada por IRQ](milestone-26.md)
El hito 27 fija el 100 % en las capturas de referencia e incluye 150 % con
animaciones, 200 % con movimiento reducido y selección automática. En cada
arrastre espera la posición final registrada tras presentar el framebuffer.
[Escala DPI](milestone-27.md)

Desde el hito 29, la prueba entra a Configuración con Tab e Intro. Pulsa
Espacio y luego cambia el ajuste por clic tras reabrir la ventana. Comprueba
los píxeles del interruptor y el foco. Cada reapertura comprueba si se presentó
un fotograma intermedio para Inicio y para la ventana.
[Control de movimiento](milestone-29.md)

Desde el hito 32 QMP escribe la consulta «Resolución» mediante PS/2, verifica
el caso sin coincidencias y corrige la consulta con Retroceso. Abre Pantalla
con Intro y Configuración con un clic en otro resultado filtrado. La prueba
espera los contadores de búsqueda publicados después de presentar la imagen.
[Búsqueda de Inicio](milestone-32.md)

Desde el hito 34 QMP abre Información del sistema desde Inicio, comprueba la
apertura animada o inmediata según el perfil y cierra con Intro. El verificador
coteja las máscaras Inter de los valores capturados con la topología validada,
la memoria utilizable y el framebuffer que el kernel registra al arrancar.
`Run-Qemu.ps1 -Capture` guarda además la captura `*-system-info.png`.
[Panel de información](milestone-34.md)

Desde el hito 36, `-Capture` fija el RTC de la VM para comprobar las fechas
del calendario por separado del reloj del host. `-ClockRollover` inicia la
VM cerca de medianoche y comprueba que ambos relojes y el panel se actualizan
en reposo. El proceso interactivo sin `-Capture` usa el RTC normal de QEMU.
[Reloj y calendario](milestone-36.md)

[Hito interactivo](milestone-20.md) · [Fondo oficial](milestone-21.md) · [Texto nativo](milestone-23.md)

El hito 22 exige una ida y vuelta de evento por cada AP y verifica las IPI
recibidas. Con dos o más AP añade entrega entre pares. También comprueba la
precedencia de plazos y la destrucción del evento antes de que reanuden los
hilos. El caso de una CPU cubre la señal retenida. [Hito 22](milestone-22.md)
El hito 24 exige una entrega desde la IRQ del temporizador en el BSP y una
ida y vuelta entre el BSP y un AP cuando hay varias CPU. La prueba comprueba
IF, ambas IPI y la recuperación de recursos. [Hito 24](milestone-24.md)

`nmake sanitizers` ejecuta las suites hospedadas de memoria, PE, reloj,
framebuffer, escritorio y texto con clang-cl, ASan y UBSan, incluido stack-use-after-return y
terminación ante UB. Usa runtimes de la instalación
LLVM vía PATH temporal. Objetos, listados, binario, PDB y logs quedan bajo la
variante `clang/Debug/sanitizers` de cada directorio de artefactos. No se enlazan
sanitizers, UCRT ni dependencias Windows en el kernel freestanding.
El script se llama ahora `tools/Test-MemorySanitizers.ps1`; sustituye al nombre
limitado a PMM del hito anterior.

Los logs se guardan en `build/logs`. No se ha ejecutado aún fuzzing sostenido
ni depuración remota LLDB/GDB. ASan/UBSan cubren los tests de host de memoria,
no el kernel completo. Las otras validaciones siguen pendientes,
no resultados implícitos de pasar las pruebas actuales.

Problemas resueltos durante el hito: construcción incorrecta de rutas QEMU,
incompatibilidad Unicode de su build Windows (alias corto), IDE solo lectura
(snapshot), colisión de símbolos MASM con la CRT del test, comandos NMAKE con
separadores `/` sin comillas, y reinicialización redundante de Developer Shell.
En el hito de CPU se corrigieron el tamaño del operando MASM de LGDT/LIDT y el
splatting de un único argumento PowerShell: se requiere un `string[]` explícito
para no dividir `--smoke` en caracteres.

Antes de subir versiones de compilador, repetir la matriz, inspeccionar imports y
ensamblador, comprobar el boot de Debug/Release y revisar cambios de protocolo.
