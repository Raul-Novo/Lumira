# Hito 41 · Eventos compartidos entre procesos

El Executive puede asignar al lanzar procesos dos handles que se refieren
al mismo evento. El proceso receptor puede esperar por él y el emisor
puede señalarlo. Cada handle pertenece a su propia tabla y concede solo
el derecho que eligió el lanzador.

## Concesión y vida útil

`process_grant_event` recibe un evento vivo y un ID en estado
`PROCESS_CREATED`. El llamador elige `PROCESS_EVENT_WAIT` o
`PROCESS_EVENT_SIGNAL` y conserva su propia referencia. La tabla hija
adopta la referencia adicional. Si está llena, el gestor deshace la
reserva y conserva el parámetro de salida. El lanzador entrega al hijo
su handle de 64 bits mediante el argumento de entrada del PE32+.

Un handle concedido permite cerrar la referencia. Intentar usar el otro
derecho o duplicarla devuelve `LUMIRA_NATIVE_ACCESS_DENIED`. Un token
emitido en otra tabla devuelve `LUMIRA_NATIVE_INVALID_HANDLE`.
Este hito conserva las operaciones de espera, señalización y cierre de
la ABI v3. La [ABI v4](milestone-42.md) incorpora extremos de canal.

El planificador cuenta las referencias bajo el mismo lock que protege
el registro y la cola de cada evento. Al cerrar una referencia ajena
a un hilo bloqueado, el evento se conserva mientras otro propietario
lo retenga. La última liberación destruye la instancia. Si todavía hay
una espera en cola cuando se intenta soltar la última referencia,
el planificador devuelve `SCHEDULER_IN_USE` y conserva esa referencia.

Al abandonar un proceso que aún no se ha iniciado, el gestor drena sus
handles. En un proceso lanzado, el drenaje ocurre antes de publicar el
estado terminal. `process_query` entrega el estado de su hilo cuando
el proceso está activo. Los procesos de usuario se ejecutan en el BSP
y el lanzador de kernel es quien concede los derechos. Quedan pendientes
la transferencia iniciada desde Ring 3 y los procesos en AP.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada usa el mismo evento en dos tablas y verifica que
sus handles son distintos, que los permisos se comprueban por separado
y que cerrar cada concesión libera una referencia.

En QEMU, el lanzador llena la tabla de un proceso sin iniciar, comprueba
el fallo de la siguiente concesión y cierra el proceso. Lanza al receptor
y consulta su estado hasta que su hilo está bloqueado. Libera su propia
referencia mientras el receptor sigue en la cola. Solo entonces lanza
al emisor. El emisor señala y cierra su handle. El receptor termina la
espera con éxito y confirma que la señal se consumió. El runner exige
`PROCESS:SHARED_EVENT:WAITING`, `PROCESS:SHARED_EVENT:OK` y la devolución
de memoria de los procesos.

La matriz validó cinco builds PE32+ con MSVC, Clang e Intel, 19 arranques
con eventos compartidos, 46 pruebas de fallos y nueve perfiles gráficos.
También pasaron clang-format, clang-tidy y las pruebas hospedadas con
ASan y UBSan.
