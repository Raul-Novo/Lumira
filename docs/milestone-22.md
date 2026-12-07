# Hito 22 · Eventos compartidos entre CPU

Los hilos de kernel pueden esperar y señalar el mismo evento desde distintas
CPU. La prueba recorre BSP → AP → BSP para cada procesador secundario y
verifica una entrega entre dos AP cuando la topología lo permite. Los
eventos locales y las esperas por plazo siguen disponibles en la misma API.

## Publicación y entrega

Un bloqueo en memoria WB protege el registro de eventos y el resultado de cada
espera. Cada evento encadena a sus hilos en una FIFO global. Cada CPU conserva
su propia lista de espera y su cola de listos. El emisor selecciona un hilo
elegible en la FIFO, retira su referencia al evento y guarda el resultado.
Copia el destino bajo el bloqueo y envía la IPI después de soltarlo. La CPU
receptora mueve sus propios hilos a la cola lista. La IPI acusa la recepción
y permite salir de reposo. [Contrato de esperas](scheduler-waits.md)

El bloqueo usa las intrínsecas `_InterlockedCompareExchange` y
`_InterlockedExchange` con IF local enmascarado. Sus secciones cubren
metadatos y un muestreo de HPET. La asignación, la liberación del heap,
la invalidación remota de TLB, el cambio de contexto y el envío de IPI
quedan fuera de esas secciones. Tras conceder una señal, un fallo al
enviar el despertar detiene al emisor con diagnóstico porque el resultado
ya es visible. [Intrínsecas de Microsoft](https://learn.microsoft.com/en-us/cpp/intrinsics/interlockedcompareexchange-intrinsic-functions) · [Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)

El registro y las listas se recorren de forma lineal. Las afinidades fijas,
el presupuesto del transporte AP y el uso desde hilos de kernel siguen
vigentes. La señalización desde IRQ y la migración de hilos quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke -CpuCount 4
.\tools\Run-Qemu.ps1 -Smoke -CpuCount 32 -MemoryMiB 512 -TimeoutSeconds 60
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La autoprueba lee el contador de IPI en cada receptor. Verifica que el
primer hilo encolado gana aunque pertenezca a otra CPU, que las señales
retenidas se fusionan y que los eventos locales se rechazan en los AP.
En el ensayo de plazos, el BSP mantiene encolado un hilo vencido mientras
un AP concede la señal al siguiente. El BSP demora la entrega hasta después
del segundo plazo, mueve ambos hilos a listos y destruye el evento antes
de reanudarlos. El primero devuelve `SCHEDULER_TIMED_OUT` y el segundo
`SCHEDULER_OK`. También se comprueba `SCHEDULER_IN_USE` antes de retirar
las referencias y la recuperación de pilas, heap y páginas al finalizar.
