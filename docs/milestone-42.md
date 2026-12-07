# Hito 42 · Canales de mensajes entre procesos

El [hito 44](milestone-44.md) amplía estos canales con mensajes de longitud
variable. Aquí se recoge el contrato original de la ABI v4.

El lanzador de kernel crea un canal unidireccional y cede sus dos extremos.
Cada proceso recibe un handle de 64 bits en el argumento de entrada del
PE32+. El extremo de envío permite transmitir y el de recepción permite
leer. Cada extremo tiene un propietario y puede cerrarse por separado.

## ABI v4

La consulta de versión devuelve 4 y se conservan las operaciones 0 a 10.
La puerta recibe el número de operación en RAX, el handle en RCX y el
mensaje o la duración en RDX. Devuelve el estado en RAX y el mensaje de
recepción, o cero, en RDX. El stub de recepción copia ese valor a la
dirección opcional en Ring 3.

| RAX | Operación | Segundo argumento en RDX | Comportamiento |
| --- | --- | --- | --- |
| 11 | `LUMIRA_NATIVE_SEND_MESSAGE` | Escalar de 64 bits | Envía sin bloquear. Devuelve `LUMIRA_NATIVE_QUEUE_FULL` (9) si se ocupan los cuatro lugares |
| 12 | `LUMIRA_NATIVE_RECEIVE_MESSAGE` | Plazo relativo en nanosegundos | Recibe por orden de envío. Cero consulta de inmediato. Si el canal está vacío y el emisor sigue vivo, el vencimiento devuelve `LUMIRA_NATIVE_TIMED_OUT` |

El cierre de un emisor despierta al receptor. Los mensajes pendientes se
entregan antes de `LUMIRA_NATIVE_PEER_CLOSED` (10). Cerrar el receptor
descarta la cola y las llamadas del emisor reciben el mismo estado.
Los errores de tipo, ámbito, permisos y plazo usan códigos existentes.
Los handles de canal carecen de derecho de duplicación.

## Cola, espera y propiedad

La cola circular tiene cuatro mensajes de 64 bits. Al pasar de vacía a
ocupada, el canal señala un evento de lectura del planificador. La
recepción vuelve a comprobar la cola tras cada despertar y conserva
el plazo original. El trabajo se ejecuta en el BSP con el CR3 del
kernel. La espera devuelve el procesador al planificador con la
continuación de usuario aparcada.

`process_install_endpoint` admite procesos creados y transfiere la
propiedad al adoptar el extremo. Una negativa conserva el extremo
en poder del lanzador y deja su salida intacta. Si el proceso abandona
el arranque, termina o sufre una excepción, el gestor cierra el handle
como parte de su drenaje. El cierre final libera tanto el evento como
la memoria de la cola. La creación revierte la reserva cuando falla el
evento. Un fallo de invariantes devuelve `IPC_CORRUPT` y requiere
detener el kernel.

El contrato admite un emisor y un receptor. Las aplicaciones obtienen
los extremos por concesión de kernel. Los mensajes de longitud variable
y los procesos en AP quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas ejercitan la cola circular, saturación, reuso,
vencimiento, liberación y retroceso de una creación incompleta.
QEMU observa al receptor bloqueado antes de lanzar al emisor. Comprueba
que ambos respetan la dirección de sus handles y verifica todos los
bits y el orden de los cuatro mensajes. Una segunda instancia bloquea
un receptor con la cola vacía y abandona el proceso emisor antes de que
se ejecute. La liberación de su extremo despierta al receptor con fin
de canal. El runner exige `PROCESS:CHANNEL:OK`,
`PROCESS:CHANNEL:EOF` y la recuperación de los recursos.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel.
Pasaron 19 arranques con ambos recorridos de IPC, 46 pruebas de fallos
controlados y nueve perfiles gráficos. También pasaron clang-format,
clang-tidy, ASan y UBSan.
