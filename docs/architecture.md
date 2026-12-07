# Arquitectura de cajas negras

## Módulos presentes

| Módulo | Entrada y salida | Estado, ownership y errores |
| --- | --- | --- |
| Entrada x86-64 | Transferencia Limine → `kernel_main()` | Pila propia; terminal, no caller; IF=DF=0 |
| Boot | Consultar el arranque y la topología, publicar entradas AP → `BootStatus` | Respuestas prestadas, snapshots propios y publicación de AP una sola vez |
| CPU | Instalar tablas, registrar `#BP` y entrar, suspender o salir de Ring 3 en el BSP. | La entrada Ring 0 conserva IF=0. Cada ejecución tiene una pila de transición exclusiva con guardas. |
| Arranque SMP | Topología y raíz del kernel → AP inicializados y estacionados | El BSP reserva recursos antes de publicar. El registro privado de cada AP comunica el resultado |
| APIC local | Inicializar la CPU actual y enviar IPI física a un ID → `HalIpiStatus` | Un mapeo UC persistente. El ICR y el EOI pertenecen a la CPU que los escribe |
| Temporizador local | Descubrir, inicializar, armar, detener y leer ticks | BSP, MMIO UC prestado. Atiende y reconoce el vector local registrado en CPU |
| ACPI | RSDP físico y lector de memoria → HPET, presencia del 8042 y topología MADT | Lee vistas acotadas y devuelve valores propios |
| I/O APIC | Mapeos UC, GSI y señales eléctricas → rutas físicas al xAPIC | El BSP programa y verifica las entradas con IF=0 |
| Entrada PS/2 | Bytes de teclado y ratón → FIFO acotada de eventos | Productor IRQ y consumidor BSP serializados con IF=0. El core publica el evento del planificador |
| Reloj monotónico | Inicializar y consultar nanosegundos transcurridos | BSP, HPET posee el contador y toma prestado su mapping UC |
| Tiempo civil | Fecha de arranque y nanosegundos transcurridos → minuto UTC y siguiente plazo | Convierte por valor. La sesión de escritorio posee su proyección, sin punteros al cargador |
| Servicio de temporización | Periodo en nanosegundos → ticks con callback. Plazo monotónico → ventana de reposo | BSP, propiedad exclusiva del temporizador. Reutiliza la fuente periódica para despertar y desarma cada disparo único |
| Planificador FIFO | Crear y despachar hilos, administrar eventos y ejecutar un contexto de usuario desde un hilo del BSP. | Cada CPU posee sus colas con IF local. El callback de usuario vuelve al CR3 del kernel antes de publicar la rotación. |
| Diagnóstico | Texto acotado/entero → salida serie | Sin asignación; fallo de UART terminal; no reentrante |
| Memoria física | Requisitos/inicialización, allocate/free, estadísticas/auditoría → `PmmStatus` | Handle opaco; metadatos en páginas reservadas; solo rangos usables; BSP serializado |
| Memoria virtual | Raíces de supervisor y usuario, mapeo y copia validada → `VmmStatus` | El BSP serializa las mutaciones. Cada raíz de usuario posee las tablas bajas y toma prestadas las entradas altas solo mientras se ejecuta. Las copias requieren el CR3 del kernel. [Contrato de copia](milestone-44.md) |
| Arena virtual | Crear/asignar/liberar/consultar/destruir → `VmArenaStatus` | Posee datos y metadatos. Regiones RW/NX con guardas y propiedad explícita |
| Heap | Crear/asignar/liberar/consultar/destruir → `HeapStatus` | Posee regiones de arena. Bloques alineados, metadatos fuera de los datos y reclamación de regiones vacías |
| Layout del kernel | Headers PE acotados → `KernelImage` | Produce regiones y permisos del kernel residente |
| Cargador de usuario | Bytes de un PE32+ nativo → `UserImageStatus` y handle opaco | Posee el CR3 privado, las páginas de imagen y la pila de usuario. El fichero se toma prestado durante la carga |
| Gestor de procesos | Crear desde PE32+, arrancar, consultar, esperar y cerrar por ID | Posee imagen, pilas, hilo y evento hasta el cierre. Conserva la salida o excepción por proceso |
| Llamadas nativas | Operación y argumentos → estado y valor, copia a usuario o salida del proceso | El proceso vincula un contexto por hilo. CPU presta la pila de transición y restaura el contexto. [ABI original](milestone-37.md) · [ABI v8](milestone-50.md) |
| Tabla de handles | Identidad, eventos, extremos y permisos de transferencia → handles con derechos | Cada proceso posee su tabla. La cesión retira el handle de origen sin cerrar el extremo. |
| Eventos nativos | Handle y derechos → señal o espera con plazo | El Executive entrega el trabajo diferido bajo el CR3 del kernel y usa los eventos del planificador. [ABI v3](milestone-40.md) · [Concesiones entre procesos](milestone-41.md) |
| IPC | Extremos de envío y recepción → mensajes de hasta 256 bytes y fin de canal | El lanzador puede ceder extremos a procesos distintos. Un proceso puede crear un canal y recibir ambos. El último cierre libera la cola. [IPC y buffers](milestone-44.md) · [Creación](milestone-46.md) |
| Transferencia de extremos | Permiso de destino y extremo → recepción con espera opcional | El buzón posee el extremo pendiente. Los permisos conservan la referencia al buzón y reciben un estado de cierre cuando el dueño termina. [Transferencia](milestone-48.md) |
| Servicios nativos | Identificador que autoriza el lanzador → permiso IPC para una instancia | Cada cliente posee sus vinculaciones. El gestor publica el identificador de un servicio activo. Al terminar el servicio, se cierra su buzón. [Arranque y descubrimiento](milestone-50.md) |
| Supervisor del reloj | Imágenes PE32+ y referencia UTC → servicio y cliente supervisados | Un cliente Ring 3 autorizado consulta el reloj y devuelve las muestras al supervisor. El supervisor recupera los procesos terminales y limita los arranques. [Cliente y reconexión](milestone-54.md) |
| Reloj de sesión | Muestra con instante monotónico y referencia del arranque → minuto UTC y plazo absoluto | El escritorio copia la muestra en el BSP y mantiene el evento que comparten el supervisor y la entrada. [Reloj de sesión](milestone-56.md) |
| Serie | Inicialización, buffer con longitud, entero hexadecimal → `bool` | UART COM1, BSP único; falso por ausencia, uso inválido o timeout |
| HAL I/O | Puerto y valor → entero/void | ABI Microsoft; Ring 0; funciones leaf sin ownership |
| Runtime | Rango válido → destino | Sin asignación ni recuperación; ABI de helpers del compilador |
| Core | Arranque validado → diagnóstico y halt | Decide la política fatal, no los detalles de Limine o UART |

Dependencias: core → boot/CPU/PMM/VMM/arena/heap/layout/diagnóstico/serial/HAL/temporizador; VMM → PMM/paging x64;
temporizador → CPU/APIC local/HAL I/O;
APIC local → CPU e instrucciones de control de IRQ;
reloj → HAL HPET, core → lector ACPI/reloj;
servicio de temporización → reloj, temporizador local y estado IRQ;
escritorio → tiempo civil y plazos del planificador;
planificador → contexto CPU/estado IRQ, heap, arena, reloj y servicio de temporización;
heap → arena, arena → PMM/VMM;
layout → contrato de permisos VMM; cargador de usuario → lector PE, PMM, VMM y heap;
gestor de procesos → cargador de usuario, planificador, arena y heap;
servicio IPC nativo → tabla de handles, VMM e IPC; canal IPC → heap y planificador;
CPU → diagnóstico/HAL;
diagnóstico → serial/HAL; boot → protocolo privado; serial → HAL;
entradas BSP y AP → sus continuaciones de arranque. Las estructuras de Limine no salen
del adaptador. El core pasa los bytes del fichero al gestor de procesos.
El gestor toma prestada la raíz de su imagen para el planificador. El caller
recibe un ID y resultados por valor. [Contrato de carga](milestone-33.md) · [Ciclo de vida](milestone-35.md)

`BootInfo` es un contrato interno de esta build, no una ABI pública
estable entre versiones: todos los consumidores se recompilan al cambiarlo.

La secuencia `core/physical_startup.c` compone boot y PMM. Boot copia valores a
`MemoryRange`; PMM no importa headers de boot, HAL, UART ni Limine. El core elige
el rango de metadatos y comprueba el acceso HHDM. PMM solo interpreta el buffer
de metadatos que recibe: no convierte direcciones físicas en punteros.

El heap inicial se usa en el BSP. Los dispositivos dinámicos siguen pendientes.
PMM ofrece devolución individual de páginas
asignadas; su almacenamiento permanece reservado durante la vida del kernel.
La UART conserva un único estado privado de inicialización. Ni boot
ni serial son reentrantes o concurrentes. Los AP se inicializan sin consumir
servicios compartidos de escritura.

## Evolución

El BSP y los AP instalan GDT, TSS e IDT propias. El diagnóstico de excepciones
por UART pertenece al BSP. Los AP configuran sus APIC locales y quedan a la
espera de IPIs tras confirmar dos entregas y retornos por procesador.
El asignador físico consume la copia normalizada y distingue memoria usable de
todos los demás tipos. VMM construye tablas propias, cambia CR3 y verifica permisos
y operaciones de mapeo. Boot se retira antes de perder sus mappings. El core
crea la arena antes del cambio de raíz y el heap después. El heap
devuelve regiones completas al vaciarse. El temporizador local ya entrega IRQs
periódicas y regresa al código interrumpido. HPET proporciona el reloj monotónico
y la referencia para calibrar el temporizador. El planificador FIFO conmuta
pilas al ceder y al desalojar por tick, resuelve esperas de eventos o plazos y
devuelve los recursos de hilos terminados. Las señales remotas publican el
resultado y despiertan al procesador que debe aplicarlo. [Contrato de esperas](scheduler-waits.md)
La memoria de Limine permanece reservada. La HAL no publica estructuras privadas
del gestor de memoria.

El Executive irá ampliando la planificación SMP, el gestor de procesos
y la tabla de handles con tipos de objeto adicionales. Incorporará I/O,
seguridad, caché, configuración, mecanismos adicionales de IPC y sincronización,
PnP y energía cuando existan
consumidores verificables. Los contratos de handles, tokens y objetos precederán
a su uso por VFS y drivers. NTFS será un componente externo mediante una interfaz
estable; no manipulará estructuras privadas de memoria. Su implementación y la
selección de dependencias permisivas todavía no han empezado.

El core entrega al escritorio una copia de los valores de arranque para
Información del sistema. La GUI usa esa copia y el modo de presentación
vigente. El modelo de procesador se prepara en el BSP y el renderizador
recibe una cadena ASCII terminada. [Panel de información](milestone-34.md)

La GUI se desarrollará en paralelo con los fundamentos del Executive. Su
referencia es la maqueta local `Lumira_Shell_0.8/`. El primer consumidor
es el escritorio inicial con el panel del modo activo. El controlador PS/2
entrega teclas físicas y eventos de puntero a la sesión gráfica. El teclado
español compone texto para el lanzador. El lanzador filtra el catálogo
compartido con el compositor y las acciones de apertura. El core espera un evento
compartido que recibe la señal tras el EOI. El temporizador fija el próximo
plazo cuando hay una animación activa. La sesión consume los eventos y
conserva el foco y la preferencia de movimiento. Cada espacio de trabajo
conserva sus ventanas ordenadas de atrás hacia delante y su estado de
minimización. La última ventana visible recibe el teclado. La composición
recibe la escena activa y un descriptor de píxeles, con independencia de las
tablas del mapeo y del dispositivo de entrada. GPU, Win32 y ARM64 siguen en
el plan de evolución. [GUI nativa](native-shell.md)

La vista de tareas toma una lista de ventanas de los tres espacios.
El compositor y la entrada comparten las cotas de cada tarjeta. La sesión
comprueba la identidad de la ventana antes de activarla.
[Vista de tareas](milestone-47.md)

El fichero
`assets/resources.json` declara la instalación del fondo bajo
`Lúmira/Resources/Wallpapers/Default.png`, equivalente al destino solicitado en el
volumen del sistema. No implica que ya haya VFS, unidad C: o instalador nativo.
