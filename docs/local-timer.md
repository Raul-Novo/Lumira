# Temporizador local xAPIC

El kernel configura un temporizador periódico en el APIC local de cada CPU. El core decide cuándo habilitar la entrega y conserva la política
de arranque. El HAL controla el dispositivo. El módulo CPU administra la IDT y
la entrada y salida de la interrupción. Cada módulo consume interfaces públicas
y conserva sus propias estructuras.

## Mapeo y configuración

El HAL comprueba `CPUID` y lee `IA32_APIC_BASE` de cada CPU. Se admite el
controlador ya habilitado en modo xAPIC. La página de registros queda mapeada en
`0xffffc20000000000` mediante una página supervisor RW/NX. Se excluyen las
direcciones físicas cubiertas por el mapeo de RAM o de la imagen. El gestor
virtual selecciona una entrada UC fuerte de `IA32_PAT` para el dispositivo.
La región del APIC es MMIO y su backing pertenece al dispositivo.
[Intel SDM, vol. 3A](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf)

La inicialización local en cada CPU mantiene IF=0 y enmascara la LVT. El
BSP enmascara también los PIC heredados al enlazar el handler del vector
`0xe0` para todas las CPU. Cada AP mantiene su temporizador enmascarado hasta
que un lote solicita ticks. Si el entorno carece
de los requisitos o la lectura posterior discrepa, el core detiene el arranque.
[Inicialización del APIC e IPIs](interprocessor-interrupts.md)

`hal_local_timer_start_periodic` arma el contador periódico con divisor 16 y un
valor inicial distinto de cero. El contador se expresa en ciclos divididos del APIC.
El core estima su frecuencia con una medida contra HPET en modo de un solo
disparo y con la IRQ enmascarada. [Reloj y calibración](platform-clock.md)
`hal_local_timer_start_once` usa las mismas unidades de cuenta en modo de
disparo único. `hal_local_timer_ticks` devuelve las interrupciones gestionadas
mientras el temporizador está armado, módulo 2^64. El HAL escribe EOI antes de
llamar al callback opcional del modo periódico. Le pasa si el CS guardado
corresponde a Ring 3. Puede suspenderse la ruta
del callback después de ese punto. `hal_local_timer_stop` enmascara el
vector, pone a cero el contador inicial y desvincula el callback. Las
entregas pendientes se reconocen al llegar. El contador y los callbacks
reflejan entregas observadas con la fuente armada, incluidas las que ya
habían quedado pendientes al rearmar. Cada CPU tiene su propio estado, contador
de ticks y callback. El llamador serializa los cambios locales con IF=0. La entrega espuria retorna sin EOI.

## Entrada y retorno

La IDT conserva gates de interrupción Ring 0. En el vector de temporizador, el
stub preserva los siete registros enteros volátiles y 512 bytes de estado
x87/SSE mediante `FXSAVE64`. Los registros enteros no volátiles se conservan
por el contrato de la llamada Microsoft x64. El frame de hardware conserva
RIP, CS, RFLAGS, RSP y SS. El stub reserva 32 bytes de shadow space aparte y
llama a C con RSP alineado a 16, DF=0, x87 inicializado y MXCSR de referencia.
`FXRSTOR64` y `IRETQ` devuelven el estado al código interrumpido. Las
directivas MASM describen la reserva y el frame sin código de error.
[ABI y unwind Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64)

La ruta exige `CR0.EM=TS=0`, `CR4.OSFXSR=1`, `CR4.OSXSAVE=CET=0` y `EFER.FFXSR=0`.
Se rechaza FFXSR porque puede omitir el estado XMM en Ring 0. El trabajo de
dispositivo se completa con IF=0. El callback del planificador puede dejar
la continuación en esa misma pila hasta que vuelva a ejecutar el hilo.
Para Ring 3 se suspende sobre RSP0 y la raíz del kernel se restaura antes
de rotar la cola. [Planificación Ring 3](milestone-31.md)

El controlador espurio tiene una entrada separada. Las excepciones y los
vectores sin handler continúan por la ruta terminal existente.
[AMD64 Architecture Programmer’s Manual, vol. 2](https://www.amd.com/content/dam/amd/en/documents/processor-tech-docs/programmer-references/24593.pdf)

## Alcance y prueba

El arranque normal activa el tick de desalojo después de calibrar. Cuando un
plazo bloqueante deja una CPU sin hilos listos, el servicio espera el tick
periódico siguiente si está activo. En modo cooperativo arma un disparo y
desarma el contador al volver. El planificador consulta HPET al volver de la
IRQ. [Contrato de esperas](scheduler-waits.md)
El smoke test lo arma para 10 ms y abre ocho ventanas `STI; HLT`. Tras cada despertar,
comprueba que aumentó el contador, que se recuperó la pila y que se preservaron
los GPR volátiles, IF, DF, CF, XMM0, XMM5 y MXCSR. El probe restaura el estado
exigido por su caller antes de retornar. El runner exige el total mínimo,
el intervalo acumulado en HPET, el marcador de retorno, el de arranque y la
salida 33. Un timeout falla.

QEMU verifica el desalojo en el BSP y en cada AP. Dos AP pueden recibir ticks
y cambiar de hilo en paralelo. El I/O APIC se usa para [entrada PS/2](milestone-26.md).
Quedan pendientes x2APIC, guardas de
la pila del BSP, XSAVE e interrupciones anidadas con IF habilitado en los
handlers.
El tick permite desalojar hilos con IF habilitado. [Desalojo por temporizador](timer-preemption.md)
