# Memoria física — contrato interno v1

## Separación de responsabilidades

Boot valida y copia el mapa a `MemoryRange`, sin exponer estructuras de Limine.
La copia pertenece al caller y conserva base, longitud y tipo. Los tipos
desconocidos se convierten en reservados. La copia es completa o no modifica
ninguna salida: un buffer corto no produce un mapa parcial.

El core conserva esa copia en memoria de la imagen y selecciona un rango usable
para los metadatos. Comprueba overflow en los accesos HHDM. La garantía de que
las páginas usables están mapeadas procede del
[protocolo Limine fijado](https://github.com/Limine-Bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md#memory-layout-at-entry).
No se asume un offset HHDM constante. El hito 4 sustituye las tablas iniciales
por [memoria virtual propia](virtual-memory.md), conservando el acceso a toda
memoria usable. No se reclama memoria bootloader-reclaimable, ACPI ni de otros tipos.

PMM consume solamente `MemoryRange` y un buffer de almacenamiento suministrado
por el caller. No conoce Limine, HHDM, UART ni los detalles de la HAL. El handle
`Pmm*` es opaco; la implementación y sus estructuras están en `kernel/mm/pmm.c`.

## Inicialización y propiedad

1. `pmm_requirements` verifica rangos ordenados y disjuntos, longitudes no nulas,
   sumas sin overflow y alineación a 4096 de cada rango usable. Calcula el tamaño
   completo de metadatos, redondeado a páginas, y el total de páginas usables.
2. `pmm_initialize` recibe el mapa, un buffer virtual alineado a página, su
   capacidad y la dirección física correspondiente al inicio del buffer. Todo
   el almacenamiento requerido debe caber dentro de **un** rango usable.
3. Se copian los rangos necesarios a estructuras privadas, se inicializa el
   bitmap y se reservan todas las páginas de metadatos antes de devolver el handle.

El caller garantiza que el buffer corresponde realmente a esa memoria física,
que es accesible y exclusivo, y que sus inputs/outputs no son aliases del buffer.
Se comprueba solapamiento de rangos virtuales; no se pueden detectar aliases
físicos con direcciones virtuales distintas desde este módulo.

PMM toma prestados exactamente los bytes calculados, aunque la capacidad sea
mayor. Los bytes adicionales no se reservan ni se escriben. La copia de entrada
puede dejar de existir tras inicializar. La cabecera, los rangos privados y el
bitmap deben permanecer vivos y no ser modificados por consumidores.

No existe destructor de kernel: los metadatos viven hasta sustituir el gestor.
Descartar un allocator de host es válido cuando han terminado todos sus usuarios
y el caller asume la devolución de su almacenamiento. No se puede reinicializar
un dominio físico que todavía tenga páginas en uso por otros componentes.

## Asignación, liberación y errores

`pmm_allocate` entrega una página física de 4 KiB no asignada, alineada y contenida
en un rango originalmente usable. La dirección física cero es un resultado
válido; el estado de retorno distingue éxito y fallo. No crea mappings ni limpia
el contenido. Antes de exponer una página a un dominio menos privilegiado habrá
que limpiarla mediante el gestor de memoria virtual.

`pmm_free` acepta una página actualmente asignada. Rechaza direcciones no alineadas,
huecos, memoria excluida y metadatos; un bit ya libre produce `PMM_NOT_ALLOCATED`.
Este estado detecta una doble liberación inmediata, pero una dirección obsoleta
de una asignación anterior no lleva generación: el caller debe respetar la
propiedad de la asignación actual. No hay refcounts ni handles de aplicación.

| Estado | Significado y política |
| --- | --- |
| `PMM_INVALID_ARGUMENT` | Uso inválido, nulos, alineación o alias de salida; corregir caller |
| `PMM_INVALID_MAP` | Mapa inválido o sin páginas usables; fatal durante boot |
| `PMM_SIZE_OVERFLOW` | Requisitos no representables por `size_t`; no truncar |
| `PMM_BUFFER_TOO_SMALL` | Falta capacidad para los metadatos calculados |
| `PMM_INVALID_STORAGE` | Metadatos fuera de un único rango usable |
| `PMM_OUT_OF_MEMORY` | No quedan páginas libres; error recuperable para futuros consumidores |
| `PMM_NOT_MANAGED` | Página fuera del conjunto de memoria usable |
| `PMM_RESERVED_PAGE` | Intento de liberar metadatos del propio asignador |
| `PMM_NOT_ALLOCATED` | Página libre; incluye doble liberación y página nunca asignada |
| `PMM_CORRUPT` | Invariante interna incumplida; no continuar usando el gestor |

Todas las salidas de API permanecen intactas si la operación falla. Los errores
de uso o agotamiento no cambian el estado de asignación. Los punteros deben ser
accesibles y el handle debe proceder de una inicialización válida: no es un parser
de punteros arbitrarios de usuario ni una barrera frente a corrupción maliciosa.

`pmm_get_stats` devuelve páginas totales, reservadas para metadatos, asignadas y
libres. `pmm_check` revisa rangos privados, prefijos, reserva de metadatos, bits de
cola y coherencia entre bitmap y contadores. Detecta inconsistencias, pero no
demuestra la integridad frente a cualquier escritura arbitraria del kernel.

## Representación y costes

Se almacena un bit por página **usable**, sin reservar bits para los huecos del
espacio físico. Cada rango tiene un índice inicial en ese bitmap compacto. Los
rangos y prefijos permiten convertir entre índice y dirección mediante búsqueda
binaria. Los bits de metadatos y los bits de cola fuera del total permanecen
ocupados. Un cursor por word evita reexaminar desde cero cada asignación.

La asignación busca un word con espacio y después su primer bit libre; su peor
caso recorre el bitmap y una búsqueda binaria de rango. Liberar busca el rango
en O(log R), con R rangos usables. Estadísticas son O(1); la auditoría completa
recorre rangos, words y bits libres. No se declara latencia constante de asignación
ni se implementa todavía buddy, NUMA, reservas DMA o asignación contigua múltiple.

Las interfaces son C y ABI Microsoft x64 en el kernel actual. Los records públicos
contienen enteros de 64 bits y enums C; no son formatos persistentes ni ABI estable
entre versiones. Todos los consumidores se recompilan al cambiar el contrato.

## Concurrencia y validación

El contrato actual exige un solo CPU, llamadas serializadas y ausencia de uso
desde handlers de interrupción. El BSP lo inicializa con IF=0; no hay locking ni
promesa SMP. Esto deberá resolverse antes de permitir alloc/free concurrentes.

Los tests hospedados usan el mismo `pmm.obj` del kernel con una memoria física
sintética: rangos con huecos, todas las clases excluidas y páginas por encima de
4 GiB. Comprueban agotamiento, reutilización, protección de metadatos, salidas
intactas, límites 1/2/63/64/65/127/128/129 páginas, metadatos de varias páginas y
30000 operaciones contra un modelo independiente. ASan/UBSan instrumentan estos
tests en una variante hospedada separada.

En QEMU, el core asigna 128 páginas, escribe todas con patrones distintos y las
lee después para comprobar contenido y unicidad. Rechaza liberar metadatos y
direcciones desalineadas, libera las páginas, verifica doble liberación y comprueba
que la cuenta inicial de páginas libres se recupera. Solo entonces emite
`PMM:SELFTEST:OK`. Esta autoprueba se activa por los comandos de test; el arranque
normal únicamente inicializa y audita el gestor. Un fallo de arranque es terminal.
