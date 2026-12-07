# Reloj monotónico y calibración del xAPIC

`clock_now_ns` entrega tiempo transcurrido desde la inicialización del reloj
del kernel. HPET aporta un contador ascendente de 64 bits. El reloj avanza con
IF=0 y con el temporizador de interrupciones detenido. Varias lecturas pueden
devolver el mismo valor. Una lectura que retrocede o falla produce un error y
deja la salida intacta. Tras el arranque, cada CPU serializa sus lecturas
con IF=0 y conserva el historial de su propio ID xAPIC. Todas comparten
el mismo origen HPET. `clock_sample_ns` toma una muestra sin modificar
ningún historial. El código de calibración compara sus propias muestras.

## Descubrimiento del dispositivo

El adaptador solicita RSDP a Limine. Con la revisión base 6, la respuesta es una
dirección HHDM. El adaptador copia el valor físico al `BootInfo`. El core ofrece
al lector ACPI vistas prestadas en el HHDM antes de `boot_retire` y del cambio de
CR3. Cada vista requiere cobertura continua del rango por memoria ACPI
reclamable, NVS o reservada mapeada. Se rechazan huecos y desbordamientos.
[Protocolo Limine fijado](https://raw.githubusercontent.com/Limine-Bootloader/limine-protocol/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md)

El lector comprueba las firmas y ambos checksums de RSDP, el checksum de XSDT,
sus punteros físicos de 64 bits y la tabla del HPET primario. Lee los campos
little endian sin requerir alineación de tipos C. Acota a 4 KiB la longitud de
RSDP y de la tabla HPET, y a 1024 punteros la XSDT. La respuesta contiene solo
la dirección física e identificación del dispositivo. El lector comparte la
primitiva little endian con el parser PE y con el diagnóstico de CPU.
[ACPI 6.6, modelo de programación](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html)

Después de activar el VMM propio, el core mapea el bloque en
`0xffffc30000000000`, RW/NX y UC fuerte. La comprobación de MMIO es la misma
que para el APIC local y excluye solapamientos con memoria descrita de otros
tipos. El driver verifica el ID del bloque y el período del contador, desactiva
los comparadores y el modo de enrutamiento heredado, y habilita el contador
principal. Lee sus dos mitades con la secuencia alta, baja, alta y repite ante
un acarreo. Esa lectura tiene un máximo de intentos.
[Especificación HPET 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/software-developers-hpet-spec-1-0a.pdf)

## Calibración

Con IF=0, el HAL configura el APIC local como contador descendente de un solo
disparo, divisor 16 e interrupción enmascarada. El core toma tres muestras de
unos 10 ms. Cada lectura del contador local queda entre dos lecturas HPET y
usa el punto medio cuando la separación es de hasta 100 µs. La búsqueda de
la muestra final está acotada. Se descartan ventanas superiores a 100 ms o
sin progreso. Se usa la mediana si la diferencia entre las frecuencias extremas
es como máximo un 10 % de ella. Cada AP mide su propio contador tras el
encuentro SMP. El core espera el acuse de la medición antes de publicar su
frecuencia. Durante la medida del AP se habilitan las IPIs. El contador de
medición queda enmascarado y se detiene con IF=0 antes de retornar.
[Intel SDM, temporizador del APIC local](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf)

El resultado es la frecuencia **después del divisor**. Una rutina pura calcula
el valor entero del contador para un intervalo en nanosegundos y redondea hacia
arriba. También comprueba desbordamientos en la conversión HPET y el cálculo de
frecuencia. El smoke usa un intervalo nominal de 10 ms durante ocho entregas
de interrupción. Comprueba además que la duración acumulada en HPET esté entre
70 y 240 ms. El margen admite latencia de la VM y sirve de comprobación de orden
de magnitud. La máquina de producción inicializa el reloj con IF=0 y el xAPIC
enmascarado.

## Alcance

La plataforma comprobada usa UEFI, XSDT, HPET primario de 64 bits y xAPIC en
QEMU Q35. La ausencia de una fuente válida detiene el arranque con diagnóstico.
Quedan pendientes fuentes alternativas, suspensión y reloj civil. La lectura
monotónica mide el reloj virtual de la VM.
