# Planificador FIFO y contexto de los hilos

El núcleo del Executive mantiene una cola FIFO de hilos listos. El hilo de
arranque se registra como hilo actual y conserva su pila existente. Las
funciones del planificador operan sobre handles opacos. Los hilos del kernel
comparten Ring 0 y el mismo espacio de direcciones. En el BSP, un hilo del
kernel puede ejecutar un contexto Ring 3 con `scheduler_run_user`.

## Ciclo de vida y propiedad

`scheduler_initialize` se llama una vez en el BSP con IF=0. El planificador
toma prestados la arena de regiones y el heap durante la vida del kernel.
`scheduler_spawn` crea los metadatos en el heap y adquiere una región de pila
RW/NX redondeada a páginas, con una guarda en cada extremo. El caller elige
un tamaño que admita los frames de su función y de cualquier IRQ que pueda
recibir. La función de entrada recibe un argumento prestado. El handle se
publica al finalizar la creación. Si falla la reserva de la pila se devuelve
el bloque de metadatos y se conserva la salida anterior.

La creación añade el hilo a la cola como `READY`. Al ceder, el planificador
extrae la cabeza, pone el hilo anterior al final y marca el elegido como
`RUNNING`. Una llamada con la cola vacía vuelve directamente al hilo actual.
La misma rotación se usa al desalojar por el tick con IF habilitado.
Cuando la función de entrada retorna, el wrapper marca `FINISHED` y cambia a
un hilo listo. El terminado queda fuera de la cola. Otro hilo debe llamar a
`scheduler_reap` para desmapear la pila y devolver los metadatos al heap. Se
rechaza recoger al hilo actual o a un hilo listo. El handle termina con esa
operación. El valor de su dirección puede reutilizarse en otra asignación.

`scheduler_thread_info` devuelve una copia del estado y los límites de pila.
Las salidas requieren almacenamiento accesible fuera de las estructuras
privadas. Hay errores separados para argumentos inválidos, hilos ajenos,
hilos vivos, falta de memoria física, falta de espacio virtual y límite del
asignador. `SCHEDULER_CORRUPT` indica que falló una invariante y es terminal.
La interfaz es C interna con ABI Microsoft x64.

## Contexto de usuario

`scheduler_run_user` se invoca desde un hilo ordinario del BSP con el tick
activo. Toma prestadas la raíz privada, los mapeos de código y pila y una
pila de transición con guardas. Un tick de usuario con otro hilo listo
suspende el IRQ en RSP0. La continuación del hilo restaura el CR3 del
kernel y completa la rotación FIFO con IF=0. La próxima ejecución restaura
la raíz privada y vuelve por la continuación del IRQ. El resultado del
hilo contiene el código de salida o la excepción y el número de desalojos.
[Contrato y pruebas](milestone-31.md)

## Exclusión local

`cpu_irq_save` guarda solo IF y ejecuta `CLI`. `cpu_irq_restore` restaura solo
ese bit. Los tokens pertenecen a su contexto y se consumen en orden LIFO.
Una región protegida de esta forma no debe ceder el procesador mientras
mantiene datos compartidos en un estado intermedio. IF protege frente a la
entrega local de IRQs enmascarables y deja fuera NMI y otros procesadores.

El planificador usa esa exclusión al modificar sus listas y llama al cambio
de contexto con IF=0. La llamada suspendida guarda el token en su propia
pila, de modo que cada contexto recupera su IF anterior cuando vuelve.
La primera activación de un hilo nuevo habilita IF en los AP y en el BSP
cuando el tick de desalojo está en marcha. El hilo que termina deja atrás su token y el que toma el
control recupera el suyo. La API pública se llama desde código de hilo. La
notificación interna del tick entra con IF=0 y la fuente reconocida.

## Colas por AP

`scheduler_enable_secondary` crea una cola por identificador xAPIC validado,
después del encuentro SMP. El handle vive durante el resto del kernel. Cada
cola tiene un hilo de reposo y su propia lista de hilos listos. El BSP posee
las colas en reposo, crea hilos con `scheduler_spawn` y recupera los terminados
con `scheduler_reap`. `scheduler_thread_info` permite consultar la cola local
desde el AP y las colas en reposo desde el BSP.

`scheduler_submit_secondary` publica una cola no vacía con IF enmascarado y
devuelve un token de lote único. El BSP puede avanzar y enviar otro lote a un
AP distinto. Mientras el token está vigente, el AP correspondiente posee
la cola y las operaciones de consulta, alta y recogida de hilos desde el BSP
devuelven `SCHEDULER_IN_USE`. Cada cola admite un lote en vuelo. Los lotes se
pueden recoger en cualquier orden.

El AP cambia de contexto con IF=0. Los hilos nuevos abren IF para recibir
IPIs y pueden ceder en su propia cola. La cesión valida el identificador de
CPU y el hilo mantiene la afinidad hasta terminar. Un lote con periodo
no nulo activa el desalojo en el AP y restaura el temporizador local al
volver al reposo. Los plazos sin evento se resuelven en la CPU del hilo.
El BSP administra las asignaciones y los handles. Los eventos compartidos
pueden usarse desde la cola del AP mientras el lote está en ejecución.
Cada lote debe devolver el control dentro del plazo del transporte.

`scheduler_collect_secondary` sondea sin bloquear y devuelve `SCHEDULER_OK`
tras adquirir el acuse. A partir de ahí, el BSP recupera la cola y puede
liberar las pilas. `SCHEDULER_IN_USE` significa que el acuse está pendiente.
`SCHEDULER_INVALID_BATCH` identifica un token ajeno, cero o ya consumido. La
variante `scheduler_wait_secondary` espera sondeando y preserva el IF del
llamador. `scheduler_submit_secondary` devuelve `SCHEDULER_NOT_RUNNING` si
la cola está vacía y `SCHEDULER_LIMIT` si se agotaron los tokens de 64 bits.

El AP confirma el lote tras reanudar su contexto de reposo. La publicación
y la adquisición del acuse ordenan el acceso a las pilas y a la cola. Si
falta el acuse, el BSP se detiene conservando los recursos del lote.
[Transporte](interprocessor-interrupts.md#despertar-de-un-ap)

## Frame de contexto

`cpu_context_switch` es una llamada ordinaria del ABI x64. `CALL` deja la
dirección de retorno. MASM guarda RBX, RBP, RSI, RDI y R12–R15, reserva un
área alineada para los 512 bytes de `FXSAVE64` y publica el RSP suspendido.
Después carga el RSP del hilo elegido, repone el estado con `FXRSTOR64`,
recupera los registros no volátiles y ejecuta `RET`. Solo el módulo CPU
conoce el layout. Las aserciones C comprueban el tamaño y los offsets que
usa el stub MASM. DF permanece a cero en el límite de llamada.
[Convenciones de llamada Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention)

La primera activación consume un frame preparado en el extremo alto de la
pila. El frame inicializa el entorno x87/SSE y lleva la función y su argumento
en R12 y R13. El trampoline reserva 32 bytes de shadow space y hace la primera
llamada alineada. Es una frontera de unwind sin caller anterior. En la rutina
de conmutación, la metadata PE describe el prólogo y los registros guardados.
El kernel todavía carece de unwinder y no se atraviesa una conmutación entre
pilas para desenrollar una llamada.

El soporte se comprueba en el arranque. Esta implementación usa estado
legado x87/SSE y requiere IF y DF a cero en la conmutación, OSFXSR activo,
EM/TS limpios y CET, OSXSAVE y FFXSR desactivados. IRQs y cambio cooperativo
comparten esa comprobación de estado.
[AMD64 Architecture Programmer’s Manual, vol. 5](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/26569.pdf)

## Verificación en QEMU

El smoke crea dos hilos con pilas de 64 KiB y comprueba las guardas. Los dos
ceden seis veces cada uno, en el orden esperado. El probe MASM comprueba
los ocho GPR no volátiles, XMM6, XMM15, MXCSR, el control x87 e IF, con
valores distintos en ambos hilos. Cada hilo verifica también que una
variable local conserva su valor en su propia pila. El probe de exclusión
verifica que un save anidado no reactive IF prematuramente.

La prueba rechaza recoger un hilo vivo, verifica el desmapeo tras recoger
ambas pilas y compara los contadores de PMM, VMM, arena y heap con los
valores iniciales. Otra petición solicita una pila demasiado grande tras
reservar los metadatos. El test exige que la creación falle sin publicar
un hilo ni perder páginas. La imagen sin modo de prueba inicializa la cola
y conserva al hilo de arranque como único hilo.

Las colas tienen afinidad fija y pueden usar desalojo y esperas con plazo.
Las de los AP reciben lotes asíncronos y despiertan con IPIs al recibir
señales remotas. Quedan pendientes migración, prioridades, procesos y planificación de
contextos de usuario en los AP. [Contrato de esperas](scheduler-waits.md) · [Desalojo por temporizador](timer-preemption.md)
