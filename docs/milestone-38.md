# Hito 38 · Handles del Executive y ABI v2

Cada proceso posee una tabla de handles. El primer objeto accesible es su
identidad, que contiene el ID asignado por su gestor. Dos handles abiertos
pueden mantener referencias independientes al mismo objeto. Los eventos
se incorporaron en la [ABI v3](milestone-40.md).

## Operaciones en Ring 3

La consulta de versión devuelve 2. Las operaciones 0 a 2 conservan su
contrato. Las llamadas nuevas usan los mismos registros y el mismo
[stub Microsoft x64](milestone-37.md).

| RAX | Operación | RCX | Resultado con éxito en RDX |
| --- | --- | --- | --- |
| 3 | `LUMIRA_NATIVE_OPEN_CURRENT_PROCESS` | 0 | Handle con derechos de consulta y duplicación |
| 4 | `LUMIRA_NATIVE_QUERY_PROCESS_HANDLE` | Handle con derecho de consulta | ID de proceso |
| 5 | `LUMIRA_NATIVE_DUPLICATE_READ_ONLY` | Handle con derechos de consulta y duplicación | Nuevo handle con derecho de consulta |
| 6 | `LUMIRA_NATIVE_CLOSE_HANDLE` | Handle válido | 0 |

Un handle es un valor opaco de 64 bits ligado a una tabla. Los valores
emitidos durante el arranque se reservan hasta apagar el sistema. Cerrar
un handle invalida ese valor de inmediato. Otro handle al mismo objeto
continúa siendo válido, aunque se haya cerrado el que lo originó.

Los códigos de estado nuevos son `LUMIRA_NATIVE_INVALID_HANDLE` (3) para
un handle cero, ajeno o cerrado, `LUMIRA_NATIVE_ACCESS_DENIED` (4) cuando
faltan derechos y `LUMIRA_NATIVE_HANDLE_LIMIT` (5) al alcanzar la capacidad.
Cada tabla aloja 16 handles simultáneos. Una llamada fallida devuelve RDX=0.
El derecho de duplicación pertenece a cada handle. La copia de solo
lectura admite consultas y cierre. Duplicarla devuelve acceso denegado.

## Propiedad y reclamación

El gestor reserva la tabla antes de publicar el proceso. Si la reserva
falla, revierte la carga y deja intacto el ID de salida. La tabla contiene
el objeto de identidad y sus entradas. El proceso presta la tabla al
adaptador de llamadas durante sus turnos en Ring 3. El planificador y CPU
transportan un contexto opaco.

Las operaciones se serializan en el BSP con interrupciones enmascaradas.
Las búsquedas están acotadas por la capacidad y las llamadas operan sobre
la memoria previamente reservada. Un token nuevo nunca se asigna a una
entrada usada. Si se agota el espacio de 64 bits, las nuevas aperturas
devuelven el estado de límite y los handles vigentes siguen utilizables.

Al recibir una terminación o una excepción de usuario, el hilo del Executive
cierra todas las referencias antes de publicar el estado terminal y despertar
al que lo espera. `ProcessInfo.handles_closed_on_exit` recoge el número de
cierres en esa fase. Al cerrar el ID de proceso, el gestor libera la tabla
reclamada junto con los recursos del cargador. El objeto se limita a la
identidad propia. La transferencia entre procesos, el espacio de nombres
por rutas, los tokens y las ACL quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas abren dos tablas con el mismo ID numérico y comprueban
que el token de una se rechaza en la otra. También verifican los derechos de
la copia, el agotamiento de la tabla, la reutilización de entradas, los
cierres repetidos y la reclamación de referencias.

En QEMU, dos instancias nativas prueban los derechos, el cierre y la consulta
tras reutilizar una entrada. Ambas dejan una referencia para el cierre
automático. Una tercera abre un handle y toca la guarda inferior de su pila.
El Executive comprueba que la excepción también cierra la referencia. El
runner exige `PROCESS:OBJECTS:OK` y conserva las comprobaciones del cargador,
la ABI, la planificación y la devolución de memoria.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel. Pasaron 19
arranques con el marcador de handles, incluido el de 32 CPU, 46 pruebas
de fallos controlados y nueve perfiles gráficos. También pasaron
clang-format, clang-tidy y las pruebas hospedadas con ASan y UBSan.
