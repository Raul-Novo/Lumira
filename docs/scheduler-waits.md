# Esperas y eventos del planificador

`scheduler_wait_until` bloquea el hilo actual hasta recibir una señal o hasta
un plazo absoluto en nanosegundos desde el origen de `clock_now_ns`. Una espera
sin evento requiere un plazo finito y devuelve `SCHEDULER_OK` al alcanzarlo.
Una espera de evento devuelve `SCHEDULER_TIMED_OUT` si vence. El valor cero
comprueba disponibilidad de inmediato y `SCHEDULER_NO_DEADLINE` solicita una
espera indefinida con evento.

## Eventos y propiedad

El BSP crea y destruye los handles opacos. Los eventos creados por
`scheduler_event_create` tienen alcance BSP. Los creados por
`scheduler_event_create_shared` permiten esperar y señalar desde el planificador
activo de cualquier CPU. Ambos empiezan sin señal y funcionan con rearme
automático. El caller coordina la vida de los handles y retira las copias
distribuidas antes de destruirlos. Un handle ajeno al registro, o un evento
local usado desde un AP, devuelve `SCHEDULER_INVALID_EVENT`.

Cada evento tiene una FIFO única. Una señal concede el resultado al primer
hilo con plazo vigente según la muestra de HPET tomada bajo el bloqueo. Si
todos los plazos han vencido o la FIFO está vacía, el evento retiene una
señal. Las señales retenidas se fusionan y se consumen una vez. Una nueva
espera comprueba la señal retenida antes del plazo. Una concesión hecha a
tiempo conserva su resultado aunque el hilo reanude después del vencimiento.

El destructor devuelve `SCHEDULER_IN_USE` mientras quede una referencia en
la FIFO. Conceder la señal separa de inmediato el registro del hilo y guarda el
resultado. Una expiración retira la referencia durante la revisión local. El
BSP puede liberar el evento tras retirar la última referencia, incluso con
resultados aún por entregar. `scheduler_reap` exige un hilo terminado.

## Despacho y progreso

El bloqueo compartido protege el registro, las FIFO de eventos y los
resultados pendientes. La CPU propietaria actualiza su cola con IF=0
y ejecuta `RUNNING → WAITING → READY → RUNNING`. Examina las esperas al
ceder, bloquear, terminar, señalar desde un hilo y en su tick. Cada revisión mueve las
concesiones y expiraciones al final de la cola lista y calcula el próximo
plazo. Se toma como máximo una muestra de HPET por decisión.

La señal remota publica el resultado con el bloqueo y envía la IPI de
despertar después de soltarlo. La IPI acusa la recepción. Al volver a la
pila de reposo, la CPU comprueba su propio trabajo. Los hilos que están
ejecutándose entregan las concesiones en los puntos de despacho o en el
siguiente tick si hay desalojo. [IPIs](interprocessor-interrupts.md)

Cuando se acaba la cola lista, el planificador usa el menor plazo para
programar un disparo único de APIC o esperar el tick periódico. Una espera
compartida indefinida permite dormir hasta la IPI. En ambos casos la
comprobación de la cola precede a `STI; HLT; CLI` con IF=0, de modo que una
IPI pendiente también despierta a la CPU. Al volver, HPET sigue decidiendo
qué plazos vencieron. En un AP, el dispatcher espera en la pila de reposo
del lote. El BSP recoge el lote cuando terminan todos sus hilos.
[Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)

Si el BSP queda con esperas locales indefinidas y la cola lista vacía, la
más antigua retorna `SCHEDULER_WOULD_DEADLOCK`. Un evento compartido
indefinido requiere que el caller asegure un productor. El transporte de
lotes AP conserva su plazo de supervisión de dos segundos. Las esperas se
usan desde un hilo Ring 0 y abren IF durante el reposo. Deben llamarse fuera
de un guard de IRQ o una actualización a medio hacer. Al retornar conservan
el IF del hilo. [Hito 22](milestone-22.md) · [Desalojo por temporizador](timer-preemption.md)

## Cancelación de un proceso nativo

El gestor de procesos solicita la cancelación en el BSP con IF=0. Si
el hilo espera, el planificador retira su nodo de las colas local y de
evento y lo devuelve a la cola lista. El hilo vuelve de su espera con
`SCHEDULER_INTERRUPTED` y termina la llamada diferida en la pila del
kernel. Una concesión de evento ya publicada conserva su destinatario.
La cancelación deja la señal pendiente y los demás nodos intactos
cuando el evento todavía no ha concedido la señal.
[Contrato y verificación](milestone-57.md)

## Señales desde IRQ

`scheduler_event_signal_from_irq` requiere una IRQ enmascarable con IF=0,
el planificador de la CPU que atiende la IRQ y un evento compartido vivo.
El productor reconoce su fuente de interrupción según el contrato del
HAL. El dueño del handle debe desarmar la fuente y esperar la finalización
de callbacks activos antes de destruirlo. Un planificador ajeno, un
handle nulo o IF habilitado devuelven `SCHEDULER_INVALID_ARGUMENT`. Un
evento local o ajeno al registro devuelve `SCHEDULER_INVALID_EVENT`.

La rutina publica la concesión bajo el mismo bloqueo que la señalización
desde hilos. Desacopla el hilo de la FIFO y evita recorrer las esperas
locales del procesador emisor. El receptor recoge su concesión en su
siguiente punto de despacho o tick. Si el receptor remoto está en reposo,
la IPI lo despierta para recoger la concesión. La función usa los metadatos
existentes y vuelve al callback con IF=0 y el contexto intacto. El bloqueo y el recorrido
lineal del registro y de las esperas vencidas forman parte de la latencia
de IRQ. [Hito 24](milestone-24.md)
