# Hito 44 · Buffers de usuario e IPC

El [hito 46](milestone-46.md) añade la creación de canales desde Ring 3.
Este documento describe los mensajes y el contrato de la ABI v5.

Los extremos de IPC aceptan mensajes binarios de 1 a 256 bytes. La cola
conserva hasta cuatro mensajes completos en orden de envío. Las operaciones
escalares de la ABI v4 siguen disponibles y corresponden a mensajes de ocho
bytes en el orden de bytes nativo de x86-64. Si una lectura escalar encuentra
un mensaje de otra longitud, devuelve `LUMIRA_NATIVE_MESSAGE_SIZE` y el
mensaje queda en la cola.

## ABI v5

El número de operación va en RAX, el handle en RCX y la dirección de
`LumiraNativeBuffer` en RDX. El estado regresa en RAX. La estructura tiene
24 bytes con tres campos de 64 bits en los desplazamientos 0, 8 y 16.
`address` designa memoria del proceso. `bytes` indica longitud en envío y
capacidad en recepción. `timeout_ns` debe ser cero al enviar. Al recibir,
cero consulta la cola inmediatamente y un valor positivo fija un plazo
relativo finito.

| RAX | Operación | Resultado en RDX |
| --- | --- | --- |
| 13 | `LUMIRA_NATIVE_SEND_BUFFER` | Cero. Se copia el mensaje completo a la cola antes de retornar |
| 14 | `LUMIRA_NATIVE_RECEIVE_BUFFER` | Longitud entregada en caso de éxito, longitud requerida con `LUMIRA_NATIVE_MESSAGE_SIZE` (11), cero en los demás errores |

`LUMIRA_NATIVE_INVALID_BUFFER` (12) señala que la estructura o el tramo
que se iba a copiar no satisface el contrato de memoria. Los tamaños
fuera de 1 a 256 y los plazos inválidos devuelven
`LUMIRA_NATIVE_INVALID_ARGUMENT`. El servicio comprueba el handle y sus
derechos antes de leer el descriptor. En recepción, comprueba la capacidad
y valida los bytes que ocupa el mensaje al llegar a la cabeza de la cola.
Si la capacidad es insuficiente o la copia falla, se puede repetir la
lectura con otro buffer. El estado del mensaje y el contenido del destino
se conservan.

El stub de recepción escribe el resultado opcional en Ring 3. Su puntero
debe ser disjunto del descriptor y del destino del mensaje. El llamador
puede pasar `NULL` para descartar el conteo.

## Contratos del kernel

- El Executive completa ambas operaciones en el BSP con IF=0, el CR3 del
  kernel activo y la raíz del proceso suspendida. El descriptor se copia
  una vez al principio. Al esperar se conserva esa copia en la pila del
  trabajador.
- El VMM valida rangos de 1 a 4096 bytes, excluye la página cero y la
  mitad de supervisor, y comprueba que el último byte cabe en la mitad de
  usuario. Valida todas las páginas antes de transferir el primer byte.
  Cada fragmento exige una traducción privada de usuario y un alias de RAM
  de supervisor en el mapa directo del kernel. Para escribir, ambas
  traducciones deben ser escribibles. Una inconsistencia del mapa directo
  se trata como un fallo de invariantes.
- IPC posee el contenido de la cola. Su consumidor de kernel recibe una vista
  prestada durante la entrega. El consumidor confirma el retiro después de
  completar la copia. La espera puede ceder el BSP. La entrega se ejecuta
  con IF=0 y sin ceder ni reentrar en el canal.
- Cada extremo tiene un propietario y lo concede el lanzador. El límite
  de tamaño mantiene acotadas la memoria de la cola y la duración de las
  copias. Las llamadas todavía operan con un hilo de usuario por proceso
  en el BSP.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Debug -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas comprueban la copia a través de dos páginas, los
rangos desbordados, las traducciones ausentes, la denegación de escritura
y la conservación de ambos buffers si la segunda página no es válida.
La prueba de cola comprueba el tamaño, la desvinculación del buffer de
envío y el orden después de rechazar una entrega.

QEMU comprueba una espera real en Ring 3, un mensaje binario de 256 bytes
que cruza páginas en ambos procesos y tres mensajes escalares detrás.
El receptor obtiene la longitud requerida, intenta leer el mismo mensaje
como escalar, rechaza un destino de solo lectura y vuelve a recibirlo
sin perder ningún byte. El emisor prueba referencias nulas y de supervisor.
El runner exige `PROCESS:CHANNEL:BUFFERS:OK`, el fin de un canal vacío
tras el cierre del emisor y la recuperación de los recursos de proceso.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel. Los 19
arranques positivos completaron la transferencia y el cierre del canal.
También pasaron 46 fallos controlados, nueve perfiles gráficos y el
análisis con clang-format, clang-tidy, ASan y UBSan.
