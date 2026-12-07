# Hito 24 · Eventos del planificador desde IRQ

Una IRQ enmascarable puede conceder un evento compartido a un hilo
local o remoto. El temporizador APIC sirve de productor en la
autoprueba de arranque. El temporizador acusa su IRQ en el HAL antes de
entrar al callback con IF=0. El planificador publica el resultado y el
receptor recoge la espera pendiente al volver al despacho o en su
siguiente tick. [Contrato de eventos](scheduler-waits.md) · [Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)

Se mantiene la FIFO compartida y la precedencia del plazo según HPET.
La rutina de IRQ conserva IF=0 y deja la promoción a la cola de listos
para el receptor. En la entrega remota, copia el destino bajo el bloqueo
y envía la IPI después de soltarlo. La latencia depende de la contención
del bloqueo y de la longitud del registro y de la FIFO del evento.
Los eventos de alcance BSP conservan el contrato de hilo. El
enrutamiento de IRQ de dispositivos y la conexión del teclado y del
ratón a esos eventos quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke
.\tools\Run-Qemu.ps1 -Smoke -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

En el ensayo local el BSP entra en espera con IF=0. La IRQ solo se
entrega al abrir la ventana de reposo. Concede la espera y publica dos
señales más que se fusionan en una. Se comprueba que IF habilitado es
inválido para la API de IRQ y que un evento local sigue sin señal.

En el ensayo remoto el AP se encola primero y el BSP después. Un hilo
del BSP arma su temporizador tras encolarse ambos. La IRQ del BSP
despierta al AP y la IRQ del temporizador del AP despierta al BSP.
Ambas CPU comprueban la recepción de una IPI. La prueba desarma los
temporizadores, recoge el lote y libera los hilos y el evento antes de
verificar el estado de los asignadores.

La matriz pasó 60 casos en QEMU, incluidos los arranques de comprobación
con hasta 32 CPU, cinco verificaciones PE32+ sin imports y tres perfiles
gráficos. También pasaron clang-tidy y las suites hospedadas con ASan y
UBSan.
