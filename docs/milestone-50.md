# Hito 50 · Arranque y descubrimiento de servicios nativos

El lanzador puede publicar un proceso PE32+ como servicio mediante
`process_start_service`. El gestor crea su buzón IPC, arranca el proceso y
publica el identificador en una operación serializada. El identificador es
un entero de 64 bits distinto de cero y es único entre los servicios
activos del mismo gestor. Un fallo de lanzamiento conserva el estado
`CREATED` y libera el buzón que se haya creado para ese intento.
La publicación indica que el proceso se ha entregado al planificador.
La disponibilidad del protocolo se confirma al intercambiar mensajes.

Con `process_allow_service`, el lanzador autoriza a un cliente en estado
`CREATED` a buscar un servicio activo. El cliente recibe un permiso IPC al
buscar el identificador en Ring 3. Puede usarlo para enviar un extremo al
buzón del servicio, que acepta extremos con la ABI v7. Las reglas de
dirección, capacidad y cierre del canal se aplican al intercambio.

## ABI v8

| RAX | Operación | RCX | RDX al entrar | RDX al salir |
| --- | --- | --- | --- | --- |
| 18 | `LUMIRA_NATIVE_OPEN_SERVICE` | Identificador de 64 bits | Cero | Handle del permiso o cero en caso de error |

`lumira_native_call` ya adapta los registros a la convención Microsoft
x64. En Ring 3 escribe RDX en el resultado opcional. Cada consulta correcta
crea un nuevo handle y consume una plaza de la tabla del cliente.

| Estado | Causa |
| --- | --- |
| `LUMIRA_NATIVE_ACCESS_DENIED` | El cliente carece de una vinculación para ese identificador |
| `LUMIRA_NATIVE_INVALID_ARGUMENT` | El identificador es cero o RDX tiene un valor reservado |
| `LUMIRA_NATIVE_TARGET_CLOSED` | Terminó la instancia autorizada o el nombre autorizado carece de instancia activa |
| `LUMIRA_NATIVE_HANDLE_LIMIT` | La tabla del cliente está llena o se agotó el contador de referencias |

## Ciclo de vida y alcance

- Con la raíz del kernel y con IF=0, el BSP serializa la publicación y la
  terminación. El servicio desaparece de la búsqueda del lanzador al terminar.
- Las vinculaciones de `process_allow_service` y los permisos emitidos
  retienen referencias propias al buzón de la instancia original. Desde el
  hito 54, un lanzador también puede autorizar nuevas aperturas por nombre
  con `process_allow_service_reconnect`. [Reconexión](milestone-54.md)
- El cierre libera los extremos pendientes. La terminación del cliente
  y el cierre de un proceso preparado liberan sus vinculaciones. Cuando
  desaparece la última referencia se devuelven el evento y el buzón.
- El perfil de pruebas publica un servicio de comprobación en Ring 3.
  Un cliente le ofrece el extremo de envío de un canal de respuesta y
  recibe la revisión del protocolo. El hito 52 lleva este mecanismo al
  perfil normal con un reloj supervisado. [Supervisor del reloj](milestone-52.md)

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada cubre fallos de asignación, vinculaciones duplicadas,
handles independientes y acceso tras cerrar y reutilizar el identificador.
QEMU exige que el cliente sin permiso reciba un rechazo mientras el
servicio está activo, que el cliente autorizado reciba la respuesta por
IPC y que un tercer cliente autorizado observe el cierre. La prueba de
arranque también comprueba la recuperación final de recursos.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba, 46 fallos controlados y nueve perfiles de
escritorio. También pasaron clang-format, clang-tidy, ASan y UBSan.
La prueba con 32 CPU confirmó los tres resultados de servicio y la
recuperación de recursos.
