# Interrupciones entre procesadores

El BSP y los AP configuran su xAPIC local. Reservan el vector `0xe1` para las
rondas de arranque, `0xe2` para invalidación TLB y `0xe3` para despertar una
CPU. Los tres usan IPIs fijas, de flanco y destino físico unicast. Cada CPU conserva sus propios
registros APIC y su IDT. El perfil reserva `0xff` para entregas espurias en la
IDT y excluye el identificador físico `0xff`, que representa difusión en ICR.
[Intel SDM, vol. 3A, secciones 12.4–12.6](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf)

## Mapeo y activación

El BSP comprueba `IA32_APIC_BASE` y mapea la página supervisor RW/NX con
UC fuerte antes de liberar a los AP. El HAL registra una vez la dirección
y los dos callbacks mientras IF=0. El mapeo permanece residente. La misma dirección
virtual da acceso al banco de registros de la CPU que ejecuta el acceso.

Tras adoptar la raíz del kernel, cada CPU comprueba su base física, versión
xAPIC e ID de hardware. Enmascara las fuentes de la LVT, detiene el contador,
fija TPR a cero y habilita el APIC por software con vector espurio `0xff`.
El BSP enmascara además los PIC heredados al enlazar su temporizador local.
Los AP mantienen su temporizador enmascarado hasta que se activa un lote con
desalojo.

## Envío, recepción y respuesta

`hal_local_apic_send_ipi` requiere IF=0 en la CPU emisora. Comprueba que el
APIC esté disponible y rechaza el envío a sí misma o a un ID de difusión.
El tipo selecciona el vector de la operación. Si ICR sigue ocupado al agotar el
presupuesto de sondeo, devuelve `HAL_IPI_BUSY` y conserva ambas mitades del comando. Escribe el destino en ICR alto y publica la orden al
escribir ICR bajo. `HAL_IPI_OK` confirma la escritura de la orden. El
protocolo del consumidor se ocupa de confirmar que el receptor la atendió.

El stub MASM comparte la salvaguarda x87/SSE y el frame con el temporizador.
Normaliza DF y el entorno FP antes de llamar a C. El HAL lee el ID local,
escribe EOI e invoca el callback con IF=0. En el arranque, el callback
incrementa únicamente el contador del receptor. La ruta posterior al
handler usa `IRETQ` sobre la misma pila. El stub de IPI conserva el estado
interruptible y el callback de arranque no cambia la planificación.
[ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention)

El BSP prueba dos rondas por AP y mantiene una única solicitud pendiente.
El AP espera con `STI; HLT` y comprueba el retorno del handler en MASM. El
probe valida la pila, los siete registros enteros volátiles, `IF`, `DF`, `CF`,
XMM0, XMM5 y MXCSR. Una vez de vuelta en C, el AP publica el contador de
retornos y envía una segunda IPI al BSP. Un despertar espurio carece de
incremento en el contador de recepción y no genera respuesta.

Cada espera de respuesta en el BSP está acotada por HPET. El BSP abre
ventanas breves de IRQ durante el sondeo y vuelve a cerrar IF para leer el
reloj. El BSP verifica el contador del AP concreto y las cuentas totales
de todos los AP. Cada CPU tiene un único escritor para su contador de IPI.
Las publicaciones usan `XCHG` bloqueado y las lecturas acquire usan cargas
alineadas en WB. Se reintenta un ICR ocupado con un presupuesto finito.

## Invalidación TLB

El BSP termina el `INVLPG` local y publica dirección, operación y generación en
memoria WB mediante un `XCHG` bloqueado. Publicar la generación también ordena
las escrituras anteriores del árbol. Cada AP toma una copia de la generación
con una lectura acquire, valida su CR3 y ejecuta `INVLPG` para esa dirección.
Un segundo `XCHG` publica la confirmación en su slot, que solo escribe ese AP.
El BSP lee un acuse por ID, incluso si las IPIs se atendieron en otro orden.
Cada generación termina antes de iniciar la siguiente.

El BSP espera los acuses con IF=0 y un plazo de un segundo del HPET. El acuse
es una escritura en memoria WB. La ruta del AP completa la operación con IF=0
y completa la devolución al contexto interrumpido mediante `IRETQ`. Un error de reloj o envío, o
un plazo vencido, detiene al BSP antes de devolver páginas al PMM. La generación
puede volver a cero tras completar todas las solicitudes anteriores.

## Despertar de una CPU

El vector `0xe3` incrementa el contador local y escribe EOI. Después de
`IRETQ` el AP revisa su buzón de trabajo y cada dispatcher comprueba sus
propias concesiones de eventos. La comprobación precede a `STI; HLT` con IF
enmascarado. Una IPI pendiente también despierta al receptor si el emisor
publicó justo después de comprobar la cola. [Contrato de esperas](scheduler-waits.md)

`smp_work_submit` publica la entrada y el argumento en memoria WB y cambia
el estado a `WORK_POSTED` con un `XCHG` bloqueado. La llamada regresa tras
enviar `0xe3`. Una lectura acquire permite al AP usar los campos publicados.
La entrada se ejecuta fuera de interrupción con IF inicialmente enmascarado.
Debe abrir IF para trabajo prolongado y devolver el control con IF enmascarado.
Al completar la llamada en su pila de reposo, el AP publica `WORK_DONE`.

`smp_work_collect` adquiere el acuse y devuelve el buzón a `WORK_IDLE`. Cada
AP tiene un buzón independiente. El BSP guarda el instante de publicación
y comprueba el plazo de dos segundos de HPET al sondear una solicitud que
siga pendiente. Los argumentos y las pilas permanecen vigentes hasta la
adquisición de `WORK_DONE`. Tras publicar, un fallo de reloj, entrega o
acuse detiene al BSP para preservar los recursos del AP.

## Alcance

Los AP atienden IPIs sobre la pila de ejecución actual mientras trabajan
en lotes cooperativos con afinidad fija. El BSP conserva la responsabilidad
de asignar y cambiar mapeos. El smoke verifica que dos AP mantienen sus
hilos en ejecución mientras el BSP remapea una página. Cuando un lote solicita
desalojo, el AP también atiende su temporizador local. Quedan pendientes los
cambios de espacio de direcciones.
