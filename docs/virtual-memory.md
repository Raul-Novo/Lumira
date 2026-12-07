# Memoria virtual x86-64 — contrato interno v2

## Alcance y dependencias

`Vmm*` es un handle opaco de un árbol propio de cuatro niveles, con páginas de
4 KiB y permisos de supervisor o usuario. El módulo C `kernel/mm/vmm.c` usa la API pública
de PMM y primitivas MASM privadas. No conoce estructuras de Limine, PE,
UART ni políticas de procesos. `core/virtual_startup.c` compone esos servicios.

El contrato es Microsoft x64, con records recompilables, no una ABI persistente.
Las llamadas se serializan en el BSP con Ring 0 e IF=0. La raíz activa del
kernel admite shootdown de los AP. Las raíces de usuario se ejecutan en el BSP
con mutaciones deshabilitadas durante su uso. PCID, LA57 y páginas grandes
quedan pendientes. Las hojas de RAM seleccionan WB en PAT. Las de MMIO
seleccionan UC fuerte y supervisor RW/NX.

## Propiedad y ciclo de vida

`vmm_create` recibe un PMM vivo, un offset de mapeo directo y MAXPHYADDR entre
36 y 52. El caller garantiza que todas las páginas administradas por ese PMM
son accesibles mediante ese offset, antes y después de activar el árbol. Esta
precondición también permite ejecutar el mismo objeto en host sobre un pool.
`IA32_PAT` debe existir y ofrecer WB en la entrada cero. VMM conserva la lectura
inicial, comprueba que sigue igual al activar y requiere que permanezca estable
tras la activación.

Se asignan una página para el handle y otra para PML4. Las tablas adicionales se
obtienen y limpian mediante PMM. VMM es propietario de esas páginas, pero **nunca**
de las páginas de datos a las que apuntan las hojas. Crear aliases no transfiere
ownership ni añade refcounts. El caller no debe liberar datos todavía mapeados.

`vmm_destroy` libera recursivamente tablas y handle de un árbol inactivo, sin
liberar sus datos. Un árbol activo devuelve `VMM_ACTIVE`. `vmm_activate` instala
la raíz del kernel una vez por BSP. PMM y el mapeo directo deben sobrevivir al
handle.

`vmm_create_user` requiere el CR3 activo del kernel. El nuevo PML4 posee sus
entradas bajas. El dueño destruye primero los hijos. Las estadísticas de cada
hijo cuentan sus tablas propias y sus hojas bajas.

`vmm_with_user_root` carga de forma síncrona un hijo inactivo en el BSP. Copia
las entradas altas actuales de supervisor, comprueba el CR3 e invoca un callback
con IF=0. La raíz padre y el hijo rechazan mutaciones durante el intervalo. Los AP
mantienen la raíz del kernel. El callback retorna normalmente con IF=0.

Al volver, el BSP restaura el CR3 padre antes de limpiar las entradas altas
del hijo. Mientras el hijo está inactivo, el kernel puede actualizar sus
tablas altas y las consultas altas del hijo se resuelven contra el árbol
vigente del padre. La próxima activación toma prestados los mapeos actualizados.
[Planificación Ring 3](milestone-31.md)

Los punteros y handles son accesibles y pertenecen al kernel. Las salidas no se
solapan con las tablas ni con el handle. No es una interfaz para punteros hostiles
de aplicaciones. Una corrupción interna no permite asumir que el árbol sea
destruible; después de `VMM_CORRUPT` se debe detener su uso.

## Operaciones y errores

`vmm_map` instala una única página alineada y rechaza sobrescribir otra existente.
Los tres permisos son RO/NX, RW/NX y RO/X. Se rechazan direcciones no canónicas,
alineación incorrecta, bits físicos fuera de MAXPHYADDR y permisos desconocidos.
Una página física cero es válida. En hijos la dirección virtual debe ser baja
y dejar ausente la página cero. Los niveles intermedios y la hoja codifican U/S.
Los consumidores poseen las páginas de datos y las inicializan antes de exponerlas.
La API no limpia el contenido de los datos.

`vmm_map_mmio` usa los mismos límites de direcciones y propiedad del backing. Si
PAT ofrece una entrada fuerte UC, calcula los bits PAT/PCD/PWT correspondientes
para una hoja de 4 KiB. La llamada falla sin publicar la hoja cuando falta esa
entrada. El caller valida el dispositivo y evita aliases incompatibles. Los
consumidores actuales son el APIC local y HPET. `vmm_map_framebuffer` aplica
la misma política de propiedad con una entrada PAT WC. Ambos mapeos tienen
permisos RW/NX. Los mapeos de dispositivo se crean en raíces de supervisor.
`vmm_query` devuelve la política PAT codificada en la hoja.

Si faltan niveles intermedios, construye toda la rama fuera del árbol y la publica
con un último store alineado de 64 bits. El fallo de cualquiera de las tres
posibles asignaciones devuelve las páginas temporales y deja intacto el árbol.
Esto es una transacción en el contexto serializado actual; `volatile` no aporta
sincronización SMP ni permite invocarla concurrentemente.

`vmm_protect` cambia permisos y conserva accessed/dirty, U/S y el tipo PAT.
Las páginas de dispositivo conservan su política RW/NX.
`vmm_unmap` elimina la hoja, desvincula ancestros vacíos y devuelve esas tablas
al PMM. No devuelve la página de datos. La raíz permanece hasta destruir el árbol.
El caller no puede quitar ni reducir permisos de código, pilas, descriptores o
mapeos directos que sigan siendo necesarios para ejecutar estas operaciones.

`vmm_query` admite una dirección de byte y devuelve dirección física con offset,
permiso, privilegio efectivo y tipo PAT seleccionado. `vmm_get_stats` informa
raíz física, páginas de tablas, hojas y activación.
Las salidas permanecen intactas en error.

| Estado | Significado |
| --- | --- |
| `VMM_INVALID_ARGUMENT` | Nulos, alineación, dirección o permiso fuera del contrato |
| `VMM_OUT_OF_MEMORY` | PMM agotado; creación/map pueden reintentarse sin fuga |
| `VMM_ALREADY_MAPPED` | Map no sobrescribe una hoja existente |
| `VMM_NOT_MAPPED` | Query/protect/unmap no encuentran hoja |
| `VMM_ACTIVE` | Activación repetida, destrucción activa, o mutación de una raíz compartida con un hijo o activa como hijo |
| `VMM_UNSUPPORTED` | Capacidades/estado de CPU no compatibles |
| `VMM_CORRUPT` | Entrada, contabilidad o operación PMM incumple un invariante |

Las búsquedas recorren cuatro niveles. Unmap examina hasta tres tablas de 512
entradas para decidir su devolución. El bootstrap actual instala la RAM página
a página; una máquina de mucha RAM necesitará optimización de construcción y
páginas grandes, sin cambiar silenciosamente el contrato de las hojas actuales.

## Activación y TLB

MASM consulta CPUID para NX/MAXPHYADDR, verifica IF=0, EFER.NXE activo y LA57/PCIDE
desactivados. Antes de escribir CR3 establece CR0.WP y borra CR4.PGE, invalidando
también traducciones globales heredadas. El kernel comprueba el nuevo CR3 y que
es distinto del anterior. La rutina de CPUID preserva RBX; su slot de RFLAGS y el
registro guardado tienen metadata de unwind y epílogos descritos.

Cada mutación de la raíz activa ejecuta `INVLPG` local. `vmm_bind_shootdown`
permite registrar una vez un callback residente para la raíz activa. Requiere
un callback válido, IF=0 y CR3 correspondiente a la raíz. Una segunda llamada
devuelve `VMM_ACTIVE`. El callback recibe CR3 y la dirección virtual alineada.
Debe terminar la invalidación remota antes de retornar y se ejecuta sin tomar
memoria del VMM o del PMM.

`protect` preserva los bits accessed y dirty mediante `LOCK CMPXCHG`, incluso
si un recorrido de hardware los cambia durante la operación. `unmap` borra la
hoja y desvincula sus ancestros vacíos antes de invalidar. Después del `INVLPG`
local, ambas operaciones esperan a los AP. `unmap` devuelve las tablas a PMM
tras esa espera. A partir de `VMM_OK`, el dueño también puede reutilizar la
página de datos. El dueño coordina el cese de accesos y respeta el ciclo de
vida de los demás aliases.

Una página recién mapeada cambia de ausente a presente. Basta con la
invalidación local porque las CPU descartan la traducción anterior al retirar
el mapeo precedente y las entradas ausentes quedan fuera de las cachés de
paginación. La política usa una raíz compartida con PCID y PGE desactivados.
[Intel SDM, volumen 3A, secciones 5.10.4 y 5.10.5](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf)

La prueba hospedada inyecta cambios A/D entre la lectura y `CMPXCHG` y
comprueba que las tablas siguen asignadas dentro del callback. QEMU llena la
TLB de cada AP, retira el alias, reutiliza la página física anterior con otro
valor y comprueba la nueva traducción desde cada AP. [Hito 14](milestone-14.md)

## Sustitución de los mapeos de arranque

El core crea una raíz vacía y mapea únicamente:

- Los rangos `MEMORY_USABLE` en el offset HHDM recibido, RW/NX. Incluyen metadatos,
  tablas nuevas y futuras páginas asignables.
- La imagen PE32+ en su dirección nativa: headers RO/NX y secciones según sus
  características, sin hojas RWX. Incluye pilas propias, GDT, IDT y TSS.
- Las regiones permanentes de los AP al preparar el arranque SMP. El BSP las
  reserva en la arena sobre la raíz inactiva, con sus páginas de guarda ausentes.

`kernel_image_layout` interpreta headers residentes con lecturas acotadas, como
máximo 4096 bytes y 16 secciones. Verifica firma, arquitectura, base fija, tamaño,
orden/extensión de secciones, alineación y entry ejecutable. No es un cargador PE
general ni sustituye el verificador de imports del build. El parser devuelve
records propios y no retiene el buffer. La imagen física debe caber en un rango
del mapa clasificado como kernel/módulos.

Se ha revisado el [cargador PE fijado](https://github.com/Limine-Bootloader/Limine/blob/v12.9.6/common/lib/pe.c):
los headers se conservan en la imagen física. El
[protocolo fijado](https://github.com/Limine-Bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md)
garantiza la relación uniforme entre base física y virtual de la imagen, y el
acceso HHDM inicial. No se copia ni interpreta el layout de sus tablas de páginas.

Antes de activar, `boot_retire` cierra permanentemente las APIs que leen respuestas
prestadas: devuelven `BOOT_RETIRED` sin acceder al cargador. Después de activar no
se conservan los mapeos heredados de las respuestas, el framebuffer, ACPI y
MMIO ni el alias HHDM de la imagen. Esos rangos siguen reservados físicamente.
Antes de activar la raíz, el core instala el nuevo mapeo WC del framebuffer en
una apertura dedicada y verifica la ausencia de su alias HHDM. El mapa
debe cubrir todos los bytes de imagen como framebuffer. Los márgenes de
la primera y última página pueden quedar sin registrar. Cualquier rango
de otro tipo que comparta esas páginas impide el mapeo WC. Tras activar,
mapea xAPIC y HPET con `vmm_map_mmio`. El módulo de fondo opcional se conserva
por un mapeo dedicado WB y RO/NX, separado de la imagen PE y del HHDM.
[Contrato del recurso](milestone-21.md)

Hasta registrar el callback de TLB,
los AP acceden exclusivamente a regiones permanentes. El BSP lo
registra tras completar el encuentro y comprobar el reloj y las IPIs. Después,
la comprobación de arranque prueba un alias mutable en los AP mediante una
orden explícita de lectura. [Arranque SMP](smp-startup.md)

Los permisos RO/RX de la imagen se comprueban en las tablas nuevas, junto con la
ausencia de su alias HHDM. Una política W^X global requerirá retirar los alias
escribibles de cualquier página ejecutable, incluido el directo. Ese alias
permanece supervisor en el diagnóstico de usuario. El hijo expone código RO/X
y datos RW/NX a CPL 3. El aislamiento entre módulos Ring 0 queda pendiente.
[Prueba Ring 3](milestone-30.md)

## Pruebas

Los tests C usan objetos reales de PMM/VMM/parser, con sustitutos de los cuatro
hooks privilegiados exclusivamente en el ejecutable hospedado. Un decodificador
independiente comprueba PTEs, permisos, límites canónicos y físicos; se prueban
agotamiento en cada nivel, rollback, reclamación, aliases y 10000 operaciones
contra un modelo. ASan/UBSan cubren esos tests, no la ejecución del kernel.
La prueba de MMIO compara hojas UC con un decodificador independiente para
entradas PAT 3 y 5, comprueba tipos, permisos, reclamación de tablas y rechazo
de un PAT incompatible o modificado antes de activar. La prueba de raíces de
usuario compara dos árboles con la misma dirección baja, comprueba U/S en los
cuatro niveles, verifica la protección de las tablas prestadas y comprueba la
reclamación tras restaurar el CR3 padre. La siguiente activación observa un
mapa alto actualizado después de limpiar las entradas altas del hijo.

QEMU ejecuta el cambio de CR3, lectura/escritura por alias, remapeo a otra página,
protección y restauración, devolución de tablas y contadores. Tres VMs separadas
comprueban #PF real: escritura RO (error 3), ejecución NX (error 17) y lectura tras
unmap (error 0). El handler valida CR2 y RIP además del frame. Los fallos de
página terminan la ejecución que los provocó. En el diagnóstico Ring 3 se
recoge además el resultado de la excepción en el BSP.

El [asignador de regiones](virtual-regions.md) consume estas operaciones para
mapear datos RW/NX y mantener guardas ausentes. El VMM conserva la propiedad de
las tablas, y la arena libera las páginas de datos después de retirar los mappings.
