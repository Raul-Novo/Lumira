# Contrato de arranque y ABI

## Dependencias fijadas

Limine **12.9.6**, ZIP oficial con SHA-256
`d7aa69bae2cab18d2fc2ff0fdf0af8b8c8724c1be4b9460b69df774aac5c758d`.
El digest procede del campo `digest` de la API oficial de la release, no de una
huella calculada localmente y presentada como verificación independiente. Las
firmas GPG están disponibles upstream; esta integración verifica el checksum
publicado por GitHub sobre HTTPS, no una firma GPG.

Header del protocolo en revisión
`6e85ddd6f928b5b512015c4d47d1cfce2fd28079`, base revision **6**. Conserva su
licencia 0BSD. El kernel no depende de la rama móvil ni de un header del sistema.

Fuentes revisadas: [release](https://github.com/Limine-Bootloader/Limine/releases/tag/v12.9.6),
[cargador PE](https://github.com/Limine-Bootloader/Limine/blob/v12.9.6/common/lib/pe.c),
[protocolo](https://github.com/Limine-Bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md).

## PE32+

`link.exe` produce AMD64, subsistema `NATIVE`, entry `lumira_entry`, ImageBase
`0xffffffff80000000`, SectionAlignment 4096 y FileAlignment 512. Este hito usa
`/FIXED /DYNAMICBASE:NO`: no hay relocations ni KASLR. Limine carga imágenes no
reubicables si ya solicitan la mitad superior. No se convierte el kernel a ELF,
ni se ejecuta como aplicación EFI ni como programa Windows.

Las secciones de código son ejecutables y no escribibles; datos y peticiones son
escribibles y no ejecutables. `.rdata` y `.pdata` contienen datos de solo lectura
y metadata de unwind. La validación rechaza secciones W+X, imports, IAT, TLS,
relocations, CLR, rangos inválidos y entry fuera de código. El cargador proporciona
los mapeos iniciales; después PMM/VMM construyen tablas propias con permisos por
sección y retiran el alias HHDM del kernel. Véase [memoria virtual](virtual-memory.md).
No se afirma una política global de W^X frente a cualquier alias futuro.

Las subsecciones COFF `.lmreq$a`, `.lmreq$m`, `.lmreq$z` se ordenan y fusionan en
`.lmreq`. Contienen delimitador inicial, base revision, peticiones y delimitador
final, alineados a 8 bytes. El kernel lee los delimitadores para retenerlos bajo
optimización. El verificador comprueba su posición en el binario final. Los campos
modificados por Limine son `volatile`; eso no constituye sincronización entre CPUs.

No hay imports, bibliotecas de Windows, inicialización CRT, TLS ni constructores.
`memcpy` y `memset`, requeridos por generación de código, son rutinas MASM propias
con contratos de rangos válidos; no son APIs públicas seguras para entrada externa.

## Frontera de ABI

Limine entra con su contrato System V x86-64 sin FP/SIMD. No llama directamente a
una función C Microsoft. `lumira_entry` no recibe argumentos y nunca retorna:

1. Deshabilita interrupciones y limpia DF.
2. Limpia CR0.EM/TS, establece MP/NE y CR4.OSFXSR/OSXMMEXCPT.
3. Inicializa x87 y MXCSR a `0x1f80` antes del primer C generado por MSVC.
4. Establece una pila propia de 64 KiB, alineada a 16, dentro de la imagen cargada.
5. Reserva 32 bytes de shadow space y llama a `kernel_main`.
6. Si hubiera un retorno incorrecto, cae igualmente en `CLI/HLT` repetido.

En la llamada, RSP está alineado a 16; tras `CALL`, el callee observa RSP mod 16 = 8.
No se conserva el contexto del cargador porque la transferencia es terminal.
Este punto es una frontera explícita de unwind: no hay caller Microsoft al que
retornar. Las funciones C tienen metadata de unwind; las rutinas I/O y memoria
MASM son leaf y preservan todos los registros no volátiles. No usan red zone.
La pila completa está mapeada por el cargador, pero aún no tiene guard pages.

[ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention),
[formato PE/COFF](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format).

## Vida de los datos y errores

Solo `kernel/boot` conoce las estructuras de Limine. `boot_query` se ejecuta en el
BSP con IF=0 y devuelve un `BootInfo` de valores propios. Las respuestas se toman
prestadas y no se liberan. Antes de sustituir CR3 se llama a `boot_retire`:
las consultas posteriores devuelven `BOOT_RETIRED` sin acceder a esas respuestas,
cuyos mapeos se retiran. Las tablas anteriores y demás memoria del cargador
permanecen reservadas; todavía no se ha implementado su reclamación.

`boot_copy_cpu_topology` copia los ID xAPIC y el índice del BSP. El adaptador
publica las entradas de los AP con `boot_release_aps` antes de retirarse. El
shim AP lee `extra_argument` en la raíz del cargador y pasa a una pila del
kernel tras cambiar CR3. La publicación se hace una vez y bloquea nuevas
consultas de topología. [Arranque SMP](smp-startup.md)

`BootInfo` también recoge la dirección física de RSDP, calculada a partir de la
dirección HHDM que entrega Limine. El core lee las tablas necesarias para HPET
antes de sustituir CR3. La dirección del bloque HPET y su identificador se
conservan como valores. El core también comprueba la presencia del 8042 en
FADT y copia de MADT las direcciones de I/O APIC y las rutas ISA. Una vez
activo CR3, el BSP mapea cada página de registros como RW/NX y UC.
[Reloj de plataforma](platform-clock.md) · [Entrada por IRQ](milestone-26.md)

`boot_copy_memory_map` valida el mapa completo antes de escribir una copia en
`MemoryRange` del caller. Conserva los tipos conocidos y transforma tipos futuros
desconocidos en reservados. Comprueba la capacidad, mantiene todas las salidas
intactas en error y no transfiere punteros del cargador al asignador físico.

El cargador forma parte de la base de confianza. Las comprobaciones detectan
campos inválidos; no pueden demostrar que un puntero arbitrario sea accesible
sin comprobación de mapeos ni recuperación de excepciones. Las excepciones de CPU
son terminales y los fallos del parser se reportan mediante su propio contrato.
El mapa se limita a 4096 entradas
ordenadas sin solapamiento, con rangos no vacíos y memoria usable alineada a 4 KiB.
Tipos futuros desconocidos no se cuentan como usables. La suma se comprueba antes
de modificarla. El adaptador acepta `reduced-motion` y `desktop-scale=...`
como opciones del escritorio separadas por espacios o tabuladores, junto con
el formato exacto de los comandos de prueba. El descriptor de framebuffer de
`BootInfo` (ABI interna v6)
contiene la dirección física y el formato RGB de 24 o 32 bits por valor. El
adaptador deriva la dirección física de HHDM y comprueba las dimensiones, el
paso de línea, la extensión y las máscaras RGB. El core comprueba la cobertura
física con el mapa normalizado antes de usar el framebuffer. La primera escena
se dibuja tras activar el CR3 del kernel. Si Limine entrega EDID, el adaptador
valida el bloque base y copia solo las dimensiones físicas en milímetros.
[Hito gráfico](milestone-19.md) · [Escala DPI](milestone-27.md)

Los errores recuperables del adaptador son `BootStatus`; el out-parameter no cambia
al fallar. Como no existe entorno alternativo de arranque, el core convierte un
fallo de boot en diagnóstico fatal y halt. Un fallo de UART impide el diagnóstico
y también termina en halt. La prueba de QEMU no acepta timeout como éxito.

## Imagen, firmware y QEMU

El generador crea una imagen nueva de 96 MiB con GPT primaria/secundaria, CRC32,
MBR protector y ESP FAT32. Solo soporta el árbol de arranque actual, con un nombre
largo `limine.conf`; no es un controlador de filesystem. Lleva BOOTX64.EFI,
LUMIRA.EXE, configuración, avisos de Limine y `FONTOFL.TXT`, la licencia
original de Inter. El núcleo lleva las máscaras rasterizadas en `.rdata`.
El menú de arranque recibe el nombre **Lúmira** desde `limine.conf` en UTF-8.
El perfil local por defecto
incluye un módulo BGR etiquetado como `lumira-wallpaper-v1`. Limine contrasta
su BLAKE2b con `module_path`. `boot_find_module` copia solo su dirección
física y extensión, y rechaza etiquetas duplicadas y rangos no alineados.
Se retira junto a las demás consultas prestadas. [Contrato del recurso](milestone-21.md)

La imagen del arranque normal incorpora `CLOCKSVC.EXE` y `CLOCKCLI.EXE`
con las etiquetas `lumira-clock-service-v1` y `lumira-clock-client-v1`
y sus hashes BLAKE2b. El kernel valida sus rangos y los mapea de solo
lectura y NX antes de retirar las respuestas de Limine. El gestor carga
cada PE32+ en una raíz de usuario propia al activar el planificador.
Las imágenes anteriores con solo `CLOCKSVC.EXE` usan la consulta directa
del supervisor. [Cliente y reconexión](milestone-54.md)

Se reutilizan `edk2-x86_64-code.fd` (3653632 bytes) y `edk2-i386-vars.fd` (540672
bytes). Su combinación de 4 MiB ha arrancado con la máquina Q35. Los hashes y rutas
de origen se registran en `build/firmware/provenance.json`; son huellas locales de
la instalación existente, no firmas upstream. La plantilla VARS nunca se abre
escribible en QEMU. Cada ejecución crea su copia y comprueba la plantilla después.
Secure Boot está fuera del hito.

`ProcessStartInfo.ArgumentList` delimita los argumentos; el valor `file=...` nunca
incluye comillas literales. Las comas se escapan para el parser de QEMU. Esta
instalación concreta no abre correctamente rutas Unicode mediante sus APIs de
fichero. Se consulta `GetShortPathNameW` y se pasa un alias ASCII absoluto, sin
renombrar `Lúmira`. Si NTFS no ofrece ese alias, el script informa del impedimento;
no cambia automáticamente la configuración del volumen.

El disco usa `snapshot=on`, pues el dispositivo IDE rechazó una unidad marcada
solo lectura. Esto mantiene intacta la imagen base y dirige las escrituras a un
temporal de `build/`. No se adjunta ningún disco real ni interfaz de red.
