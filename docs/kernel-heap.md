# Heap del kernel

El core crea un `KernelHeap` sobre la arena virtual después de cargar las tablas
propias. El heap adquiere regiones de la arena para sus metadatos y datos. Solo
usa el contrato público de `VmArena`. VMM y PMM mantienen la propiedad de sus
propios metadatos.

## Propiedad y ciclo de vida

`heap_create` recibe una arena con mappings activos y devuelve un handle opaco.
La arena sigue viva hasta que se destruye el heap. Todas las operaciones se
serializan en el BSP con IF=0. Las funciones y registros públicos forman parte
del ABI interno Microsoft x64 de la misma compilación.

`heap_allocate` entrega un bloque de al menos los bytes solicitados, alineado a
16 bytes e inicializado a cero. El caller posee el bloque y puede acceder a los
bytes solicitados hasta liberarlo. Devuelve su dirección base al mismo heap con
`heap_free`. Las direcciones de otros heaps, los interiores y los bloques sin
una asignación vigente se rechazan. Una dirección puede reutilizarse, así que
un puntero de una vida anterior puede coincidir con un bloque nuevo. Cada
consumidor tiene que dejar de usar y de compartir sus punteros al liberar.

`heap_get_stats` mide bloques vivos, capacidad redondeada de esos bloques,
bytes mapeados para datos y bytes mapeados para metadatos del heap. Los costes
internos de la arena y el VMM se consultan en sus respectivos módulos.
`heap_destroy` requiere un heap vacío y devuelve su última región. Las salidas
de la API conservan su valor en caso de fallo. El caller asegura que son
accesibles y no solapan los metadatos privados.

| Resultado | Motivo |
| --- | --- |
| `INVALID_ARGUMENT` | Tamaño cero o puntero obligatorio nulo |
| `INVALID_BLOCK` | La dirección no es el inicio de un bloque vivo de ese heap |
| `SIZE_OVERFLOW` | El tamaño no se puede redondear a páginas |
| `NO_VIRTUAL_SPACE` | La arena no tiene un intervalo contiguo adecuado |
| `OUT_OF_MEMORY` | El gestor físico no puede respaldar la operación |
| `GENERATION_LIMIT` | Se agotaron los identificadores de regiones de la arena |
| `IN_USE` | El heap aún posee bloques entregados |
| `CORRUPT` | Falló una invariante del heap o de la arena |

Un fallo recuperable durante el crecimiento conserva las asignaciones anteriores
y devuelve el espacio obtenido para la operación. `CORRUPT` es un error fatal.
Un fallo interno al devolver una región puede interrumpir el cleanup.

## Organización de datos

Las peticiones de 1 a 2048 bytes se redondean a una de ocho clases, de 16 a 2048
bytes en potencias de dos. Varios bloques de la misma clase comparten una página.
Un bitmap registra cada bloque y se borra el contenido del bloque antes de cada
entrega. La primera asignación disponible se busca en las páginas de esa clase.
Las peticiones superiores usan una región dedicada de una o más páginas. La arena
limpia su backing y mantiene una guarda en cada extremo de la región. En una
página compartida las guardas delimitan la página, no cada bloque.

Los registros del heap residen en regiones distintas de los datos entregados.
`heap_free` busca la dirección en esos registros y valida la posición y el bitmap
antes de soltar el bloque. La búsqueda recorre páginas de registros. El coste
crece con el número de regiones, con una búsqueda acotada de hasta 256 posiciones
en el bitmap de cada página de datos. La última liberación de una página pequeña
devuelve su región. Los bloques grandes se devuelven al liberar. Una página de
registros vacía también se devuelve a la arena.

El heap no tiene caché de páginas vacías, `realloc`, alineación configurable,
sincronización SMP ni borrado garantizado al liberar. El modelo de protección
sigue siendo el de la arena y sus aliases de memoria directa.

## Verificación

La suite hospedada enlaza `heap.obj` con un backing que respeta las regiones
alineadas y permite inyectar fallos. Cubre los límites de las clases, contenido,
reutilización, propiedad, páginas de registros adicionales, desbordamiento,
rollback y un modelo de 5000 operaciones. ASan y UBSan se aplican a esa suite.

QEMU usa el PMM, el VMM y la arena reales. El kernel prueba 300 bloques pequeños
simultáneos, dos páginas compartidas, escrituras distintas y reutilización limpia.
Una asignación de 8193 bytes cruza tres páginas. El test consulta las guardas
en la tabla activa, escribe los bytes de la asignación y verifica que se retira
el mapping al liberarla. Luego compara los contadores del heap, de la arena y
del PMM con el estado previo a la prueba.
