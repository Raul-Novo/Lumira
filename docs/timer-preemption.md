# Desalojo de hilos por temporizador

El planificador FIFO rota los hilos de kernel de una CPU al ceder o al recibir
un tick de su APIC local. El arranque normal activa el modo periódico de 10 ms
después de inicializar memoria, tablas de CPU y HPET. Cada tick es una
oportunidad de cambiar de hilo. La porción restante de un hilo recién elegido
depende de la fase del contador periódico y de cuándo se habilite IF.

## Contrato del planificador

`scheduler_start_preemption` reserva el temporizador para el planificador.
El periodo se expresa en nanosegundos y debe producir una cuenta de APIC
representable y distinta de cero. La llamada devuelve `SCHEDULER_IN_USE` si
ya está activo y `SCHEDULER_TIMER_UNAVAILABLE` si falla la programación.
`scheduler_stop_preemption` lo desarma y devuelve `SCHEDULER_NOT_RUNNING`
si estaba detenido. Un retorno `SCHEDULER_CORRUPT` indica pérdida de una
invariante de propiedad y es terminal. Ambas operaciones conservan el IF
del caller. `scheduler_preemption_count` lee el número de cambios efectivos
involuntarios, módulo 2^64. El BSP puede consultar una cola de AP tras
recoger su lote.

`scheduler_submit_secondary` acepta un periodo de desalojo para el lote.
Un periodo cero selecciona cesión voluntaria. El AP arma el temporizador
con IF=0 antes de entrar en el primer hilo y lo desarma al volver a reposo,
antes del acuse. Si el contador no puede representar el periodo, la recogida
consume el token y devuelve `SCHEDULER_TIMER_UNAVAILABLE` con los hilos aún
en estado `READY`. Cada AP posee su cola y su temporizador durante el lote.

La primera activación de un hilo habilita IF cuando el desalojo está activo.
Las activaciones posteriores restauran el estado que guardó cada hilo. Las
secciones críticas del BSP con IF=0 aplazan la entrega. Las llamadas públicas
se hacen en contexto de hilo. El tick queda fuera de los contratos de
asignación y liberación de páginas. Los clientes de los allocators conservan
su obligación de serializar el acceso. Las secciones críticas evitan llamar
a las operaciones que pueden ceder o bloquear.

## IRQ y propiedad de la pila

El gate `0xe0` usa la pila actual. El hardware conserva RIP, RFLAGS, RSP y
los selectores. El stub MASM guarda los GPR volátiles y el estado x87/SSE,
normaliza DF y el entorno FP para C, reserva 32 bytes de shadow space y
llama al HAL por la capa de CPU. El HAL incrementa los ticks observados y
escribe EOI antes del callback. Así se libera el vector antes de suspender
una continuación que todavía tiene su frame en la pila.
[Intel SDM, interrupciones y APIC local](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf)

El callback trabaja con IF=0. Si el hilo está `RUNNING`, comprueba los
plazos vencidos y elige la cabeza de la cola FIFO. Si hay sucesor, el
interrumpido se pone al final y `cpu_context_switch` guarda su continuación
ABI en esa pila. Cada frame de IRQ pertenece a un hilo concreto. Las llamadas
C respetan los registros no volátiles, que se restauran al desenrollar las
llamadas ordinarias. Tras volver a esa continuación, MASM repone los registros
volátiles y x87/SSE. `IRETQ` restaura el estado de hardware y el hilo continúa
en la instrucción prevista. Tras el cambio de pila, las continuaciones del
HAL solo retornan. Pueden hacerlo aunque el temporizador se haya detenido
entretanto. El argumento del callback debe seguir vivo en ese caso.
[Convenciones de llamada Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention)

Cuando el dispatcher abre una ventana de reposo en el contexto de un hilo
`WAITING` o `FINISHED` del BSP, o en la pila de reposo de un AP, el tick
retorna al dispatcher. El dispatcher consulta
HPET y procesa el plazo en esa pila. Con otros hilos activos, el tick puede
resolver el mismo plazo y dar paso al hilo que esperaba. El modo periódico
se comparte con reposo mediante `timer_idle_until`. Con el modo periódico
detenido, el servicio vuelve a programar disparos únicos cuando son necesarios.
[Contrato de esperas](scheduler-waits.md)

El cambio mantiene una copia x87/SSE en el frame de IRQ y otra en el frame
ABI de la continuación. Las pilas deben dimensionarse para ambos frames y
la cadena de llamadas. Esta ruta cubre Ring 0, x87/SSE, una raíz de páginas
compartida y afinidad fija. El smoke ejecuta dos hilos sin cesión voluntaria
por AP y comprueba el estado tras sus interrupciones. Quedan pendientes
XSAVE, pilas de usuario, señalización desde IRQ, prioridades y migración.
