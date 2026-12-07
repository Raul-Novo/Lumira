# Asignador de regiones virtuales

`VmArena` administra un intervalo virtual asignado por el core. Cada asignación
entrega una región de 4 KiB o más, con páginas físicas puestas a cero y mapeadas
como supervisor RW/NX. Al comienzo y al final hay una página sin mapear. Dos
regiones contiguas en la arena conservan sus dos guardas independientes.

## Contrato

El core inicializa una arena de 64 MiB en `0xffffc10000000000` después del
cambio a las tablas propias. El caller cede el uso exclusivo del intervalo
completo. La creación comprueba que el rango es canónico superior, alineado,
representable, suficientemente grande y libre de mappings en el VMM suministrado.
El caller coordina otras arenas vacías y cualquier uso externo del VMM para
evitar reservas solapadas. El PMM, el VMM y el mapeo directo que ambos comparten
deben seguir vivos durante toda la vida de la arena. Todas las operaciones se
serializan en el BSP con IF=0.

- `vm_arena_create` devuelve un handle opaco respaldado por una página del PMM.
- `vm_arena_allocate` redondea los bytes solicitados a páginas y busca el primer
  hueco con espacio para los datos y ambas guardas. El resultado incluye la
  dirección alineada, los bytes accesibles redondeados, la generación y la
  identidad de la arena. El caller conserva estos cuatro campos para liberar.
- `vm_arena_free` valida el identificador completo. Tras el éxito, la dirección
  deja de ser accesible por este mapping. Puede volver a asignarse con otra
  generación. Los identificadores solo tienen validez durante la vida de su
  arena y no se deben usar después de destruirla. No autentican al caller.
- `vm_arena_get_stats` distingue capacidad, páginas virtuales reservadas por
  asignaciones (incluidas las guardas), datos mapeados, asignaciones vivas y
  páginas privadas de metadatos. VMM contabiliza sus tablas por separado.
- `vm_arena_destroy` devuelve la página del handle cuando la arena está vacía.
  Tras el éxito, el handle y todos sus identificadores quedan invalidados.

Son interfaces internas con ABI Microsoft x64. La compilación se realiza en
conjunto con sus consumidores. Las salidas deben ser accesibles y ajenas a los
metadatos internos, y conservan su valor si la operación falla.

| Resultado | Significado |
| --- | --- |
| `INVALID_ARGUMENT` | Argumento nulo donde se exige un valor, tamaño cero, alineación o rango inválido |
| `NO_VIRTUAL_SPACE` | Ningún hueco admite la región con sus dos guardas |
| `OUT_OF_MEMORY` | PMM no puede suministrar metadatos, datos o tablas |
| `CONFLICT` | La creación o el siguiente hueco elegido contiene un mapping externo |
| `INVALID_REGION` | Identificador presentado a otra arena, modificado o ya liberado |
| `IN_USE` | Destrucción solicitada con regiones vivas |
| `GENERATION_LIMIT` | Agotado el contador de generaciones de la arena |
| `CORRUPT` | Falló una invariante interna o de una dependencia |

El agotamiento físico revierte las hojas nuevas, devuelve las páginas e invalida
las traducciones a través de VMM. También devuelve cualquier página de registros
creada para la operación si acaba vacía. El fallo recuperable conserva las
regiones previas y los contadores. `CORRUPT` requiere una respuesta fatal del
consumidor porque una operación interna de limpieza puede haberse interrumpido.

## Implementación y límites

La arena mantiene una lista privada de regiones ordenada por dirección. Sus
registros crecen en páginas que alojan hasta 100 registros y se devuelven al
vaciarse. Buscar un hueco o un identificador recorre la lista de regiones vivas.
Comprobar el rango de creación recorre sus páginas una vez. El consumo de memoria
física de datos es proporcional a las páginas mapeadas. VMM sigue siendo dueño
de las tablas y PMM sigue siendo el único asignador de páginas físicas.

Las guardas detectan accesos que caen en su página a través del intervalo de la
arena. La RAM usable conserva sus aliases en el mapeo directo. El contrato es de
diagnóstico y propiedad entre módulos del kernel, sin aislamiento entre módulos.
El relleno cero se aplica antes de cada entrega, incluso a la parte redondeada de
la última página. La liberación solo devuelve el backing. Este módulo no ofrece
reserva sin backing, commit parcial, modificación de permisos, páginas grandes
ni concurrencia. El heap consume regiones de la arena para sus datos y metadatos.
Las pilas de arranque y de excepciones siguen siendo estáticas. El contrato del
heap detalla cómo mantiene la propiedad de esas regiones. [Heap del kernel](kernel-heap.md)

## Verificación

La suite hospedada enlaza PMM, VMM y la arena reales con los hooks de CPU del
test VMM. Comprueba cero sobre backing sucio, permisos, guardas, primera posición
libre con un modelo de ocupación de 5000 operaciones, identificadores obsoletos,
agotamiento virtual y reversión por agotamiento físico. Una prueba cruza el
límite de una tabla para fallar también tras haber publicado páginas de datos.

Las VMs de prueba escriben y leen 120 regiones distintas tras activar la raíz
propia, las liberan, comprueban los contadores y verifican una reutilización.
`guard-low` y `guard-high` leen un `uint64_t` dentro de cada guarda en VMs
separadas. El handler exige `#PF`, error cero, CR2 y RIP esperados. Los accesos
siguen siendo fallos terminales.
