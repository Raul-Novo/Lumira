# Hito 46 · Creación de canales desde Ring 3

El [hito 48](milestone-48.md) añade la transferencia autorizada de
extremos desde Ring 3. Aquí se describe el contrato original de la ABI v6.

Un ejecutable nativo puede llamar a `lumira_native_create_channel`.
Recibe un handle de envío y otro de recepción en su propia tabla.
Cada handle concede una sola dirección y se puede cerrar por separado.
La transferencia de un extremo desde Ring 3 requiere un contrato de
concesión entre procesos. El lanzador del kernel ya puede instalar
extremos en procesos distintos antes de arrancarlos.

## ABI v6

La operación `LUMIRA_NATIVE_CREATE_CHANNEL` (15) recibe la dirección
del resultado en RCX y exige cero en RDX. El stub MASM conserva la
convención Microsoft x64. La llamada devuelve el estado en RAX y
cero en RDX. `LumiraNativeChannel` ocupa 16 bytes, con `sender` en el
desplazamiento 0 y `receiver` en el 8. El kernel copia la pareja al
espacio de direcciones del proceso antes de devolver el control.

| Estado | Causa |
| --- | --- |
| `LUMIRA_NATIVE_OK` | Se entregaron ambos handles |
| `LUMIRA_NATIVE_INVALID_ARGUMENT` | RDX contiene un valor reservado |
| `LUMIRA_NATIVE_HANDLE_LIMIT` | La tabla o el espacio de identificadores carecen de dos plazas |
| `LUMIRA_NATIVE_NO_MEMORY` | El canal o su evento no se pueden reservar |
| `LUMIRA_NATIVE_INVALID_BUFFER` | Algún byte del resultado queda fuera de una página escribible de usuario |

Un fallo conserva el contenido del destino. Los handles de salida
solo son válidos tras un retorno exitoso.

## Propiedad y recuperación

- El servicio se ejecuta en el BSP bajo el CR3 del kernel con IF=0.
  Crea el evento de lectura y la cola, y posee ambos extremos hasta
  que la tabla los adopta.
- `object_table_attach_channel` localiza las dos entradas de handle y
  las dos entradas de objeto. Solo publica después de comprobar
  que caben ambos extremos. Un rechazo mantiene ambos extremos en
  poder del servicio, que los cierra y libera el canal.
- El VMM comprueba el rango de salida completo antes de escribir.
  Si la copia falla, el servicio cierra los dos handles de la operación
  antes de reanudar al proceso.
- Cerrar el emisor deja al receptor drenar la cola y observar el fin
  del canal. El último cierre libera tanto la cola como el evento.
  Al terminar el proceso se cierran los handles que aún conserva.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada comprueba el rechazo con una sola plaza, la
publicación con dos, el ámbito de los handles y el cierre de cada
propietario. La prueba Ring 3 llena la tabla hasta que queda una
plaza y comprueba que aún puede utilizarla después del rechazo.
Después prueba una salida nula y otra de solo lectura con dos plazas
libres y vuelve a crear el canal en esas mismas plazas. Transmite
un valor de 64 bits, comprueba los derechos, cierra el emisor y
recibe el valor antes del fin de canal. El proceso deja el receptor
abierto para verificar su liberación durante la salida.
El runner exige `PROCESS:CHANNEL:CREATE:OK` y la comprobación global
de recursos recobrados.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel.
Los 19 arranques positivos emitieron el marcador de creación.
También pasaron 46 fallos controlados, nueve perfiles gráficos,
clang-format, clang-tidy, ASan y UBSan.
