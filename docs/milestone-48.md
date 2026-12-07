# Hito 48 · Transferencia autorizada de extremos IPC

El lanzador usa `process_grant_endpoint_transfer` con dos procesos
distintos que aún están en estado `CREATED`. El emisor recibe un permiso
que apunta al buzón de ese destinatario. El permiso permite ceder
extremos IPC y se puede reutilizar. El destinatario puede aceptar
la entrega antes o después de que se ejecute el emisor.

## ABI v7

Los stubs MASM siguen la convención Microsoft x64. La puerta devuelve
el estado en RAX.

| RAX | Operación | RCX | RDX al entrar | RDX al salir |
| --- | --- | --- | --- | --- |
| 16 | `LUMIRA_NATIVE_TRANSFER_ENDPOINT` | Handle del permiso | Handle del extremo que se cede | Cero |
| 17 | `LUMIRA_NATIVE_ACCEPT_ENDPOINT` | Plazo relativo en nanosegundos, o cero para consultar | Cero | Handle nuevo o cero en caso de error |

`lumira_native_transfer_endpoint` retira el handle de origen al
depositar el extremo. Si devuelve un error, el origen conserva el
handle y su extremo. `lumira_native_accept_endpoint` escribe el
resultado opcional en Ring 3. La dirección del extremo y los mensajes
que ya estaban en su canal se conservan.

| Estado | Causa |
| --- | --- |
| `LUMIRA_NATIVE_INVALID_HANDLE` | El handle está cerrado o pertenece a otra tabla |
| `LUMIRA_NATIVE_TYPE_MISMATCH` | El argumento contiene un objeto de otro tipo |
| `LUMIRA_NATIVE_ACCESS_DENIED` | El proceso intenta aceptar sin buzón autorizado |
| `LUMIRA_NATIVE_TARGET_BUSY` (13) | El buzón ya contiene un extremo pendiente |
| `LUMIRA_NATIVE_TARGET_CLOSED` (14) | Terminó el destinatario o el lanzador lo cerró |
| `LUMIRA_NATIVE_HANDLE_LIMIT` | El receptor debe liberar espacio en su tabla y volver a aceptar |
| `LUMIRA_NATIVE_TIMED_OUT` | El buzón estaba vacío al consultar o al vencer el plazo |
| `LUMIRA_NATIVE_INVALID_ARGUMENT` | RDX tiene un valor reservado al aceptar o el plazo no cabe |

## Propiedad y concurrencia

- El buzón tiene una plaza. Mantiene el extremo abierto entre la cesión y
  la aceptación, y señala al planificador cuando hay una entrega. Tras un
  despertar, el receptor vuelve a comprobar la plaza y el plazo original.
- La tabla del emisor retira el handle sin ejecutar el cierre de IPC.
  El receptor publica el handle nuevo al aceptar. Si su tabla está llena,
  el buzón conserva el extremo pendiente.
- El proceso destinatario posee el buzón. Cada permiso conserva una
  referencia independiente. Al terminar el dueño se cierra la recepción
  y se libera cualquier extremo pendiente. Las referencias de los
  permisos permiten observar el cierre sin acceder a memoria liberada.
- El BSP serializa las operaciones bajo el CR3 del kernel con IF=0.
  El planificador puede suspender al receptor mientras espera. El
  destinatario tiene un hilo de usuario, que es el consumidor del buzón.

La autorización procede del lanzador durante la preparación de ambos
procesos. La ABI v8 amplía este mecanismo con el descubrimiento de
servicios autorizados. [Arranque y descubrimiento](milestone-50.md)

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada cubre el aislamiento del permiso, el rechazo con el
buzón lleno, la conservación de mensajes y el cierre de una entrega
pendiente. En QEMU un receptor se bloquea, recibe el aviso y libera una
plaza de su tabla para aceptar. Lee el mensaje enviado antes de la cesión
y observa el fin de canal. Otros dos escenarios prueban el abandono
de un extremo pendiente y el rechazo de un destino que ya cerró.
El runner exige los tres marcadores de transferencia y la recuperación
de recursos.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel.
Los 19 arranques positivos emitieron los tres marcadores y confirmaron
la recuperación de recursos. También pasaron 46 fallos controlados,
nueve perfiles gráficos, clang-format, clang-tidy, ASan y UBSan.
