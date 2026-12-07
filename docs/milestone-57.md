# Hito 57 · Cancelación de procesos nativos

El gestor de procesos puede retirar un proceso Ring 3 que consume CPU
o que está bloqueado en una llamada nativa. El supervisor del reloj usa
esta operación cuando pasan 2,5 segundos de tiempo monotónico del
invitado sin un informe válido. Retira inmediatamente la muestra
publicada para que el escritorio vuelva a la hora UTC del kernel.

## Contrato de cancelación

- `process_cancel` requiere un hilo del BSP con interrupciones
  enmascaradas. Acepta un proceso activo y es idempotente mientras la
  cancelación está pendiente o el proceso está en `PROCESS_CANCELLED`.
  Un proceso creado, completado normalmente o con fallo devuelve
  `PROCESS_BAD_STATE`. Un ID cerrado devuelve `PROCESS_NOT_FOUND`.
- Una petición aceptada retira el nombre de servicio en la misma
  sección con IF=0. Los permisos ya emitidos conservan la vinculación a
  su buzón original hasta que se cierra. El buzón libera cualquier extremo
  pendiente y la tabla del proceso libera sus handles.
- Un proceso listo observa la cancelación antes de la siguiente entrada
  a Ring 3. Un proceso desalojado por el temporizador ya ha restaurado
  el CR3 del kernel y devuelto la pila de transición al planificador
  antes de ceder el control al supervisor.
- Una espera de evento, recepción IPC o aceptación de un extremo se
  interrumpe en la pila del kernel. El hilo sale de la operación diferida
  antes de publicar su estado terminal y señalizar a quien espera por él.
  `process_wait` observa ese estado. `process_close` libera la imagen,
  el espacio de direcciones y las pilas una vez que termina el hilo.
- La interfaz es interna del kernel y la ABI nativa sigue en la versión
  8. La cancelación abarca el hilo nativo de cada proceso en el BSP.

## Supervisor del reloj

El cliente autorizado consulta al servicio cada segundo. Su margen de
reintentos cubre la detección de inactividad y los 250 ms de espera antes
del siguiente arranque. El supervisor conserva el límite de tres
arranques y concede al cliente hasta cuatro segundos para terminar tras
retirar su canal de informes. Las imágenes antiguas que solo llevan el
servicio conservan la comprobación inicial directa por IPC.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Build.ps1 -Target image -Configuration Release
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -ClockServiceProfile Stalled -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba de arranque requiere `PROCESS:CANCEL:OK`. Cancela antes de
entrar en Ring 3, con una espera de evento compartida con otro proceso,
en un buzón vacío y tras el desalojo de un bucle Ring 3 que señala su
inicio mediante un evento. Comprueba que el otro proceso recibe su señal,
que desaparece el nombre del servicio y que el kernel recupera sus páginas,
reservas virtuales y bloques del heap.

En el perfil `Stalled`, un ejecutable de prueba responde a la primera
consulta y queda bloqueado intentando recibir de un canal propio. QEMU
exige tres PID distintos con sus diagnósticos de watchdog y cancelación,
el cierre de dos handles por instancia y la reconexión del mismo cliente.
La prueba de escritorio comprueba que la última fuente de UTC es el
reloj del kernel.
