# Hito 40 · Eventos nativos y esperas con plazo

Una aplicación de Lúmira puede crear eventos privados de restablecimiento
automático, señalarlos, esperar y cerrarlos. El Executive reutiliza la
cola de espera y el reloj monotónico del planificador. Una señal retenida
se consume en la primera espera. Varias señales sin un hilo en espera
se acumulan como una sola.

## ABI v3

La consulta de versión devuelve 3. Se conservan los selectores 0 a 6.
El número de operación entra en RAX, el argumento principal en RCX y
el estado de retorno en RAX. RDX contiene un resultado o cero. La espera
usa también RDX como segundo argumento de entrada.

| RAX | Operación | RCX | RDX de entrada | RDX con éxito |
| --- | --- | --- | --- | --- |
| 7 | `LUMIRA_NATIVE_CREATE_EVENT` | 0 | Ignorado | Handle de evento inicialmente sin señal |
| 8 | `LUMIRA_NATIVE_SIGNAL_EVENT` | Handle que concede señalización | Ignorado | 0 |
| 9 | `LUMIRA_NATIVE_WAIT_EVENT` | Handle que concede espera | Duración relativa en nanosegundos | 0 |
| 10 | `LUMIRA_NATIVE_QUERY_MONOTONIC_NS` | 0 | Ignorado | Reloj monotónico del kernel en nanosegundos |

`lumira_native_wait_event` transporta el handle y la duración.
El stub general `lumira_native_call` pone a cero el segundo argumento.
Un plazo cero consulta y consume una señal retenida, si la hay.
Una duración positiva se convierte en un plazo absoluto finito.
Una duración que desborde el reloj o alcance su valor reservado para
esperas indefinidas devuelve `LUMIRA_NATIVE_INVALID_ARGUMENT`.

Los estados nuevos son `LUMIRA_NATIVE_TYPE_MISMATCH` (6),
`LUMIRA_NATIVE_TIMED_OUT` (7) y `LUMIRA_NATIVE_NO_MEMORY` (8).
Los estados de handle inválido, derechos insuficientes y tabla llena
conservan sus valores. Un evento nuevo concede espera, señalización y
duplicación. La copia de solo lectura concede espera. Cerrar el handle
original conserva el evento mientras quede una copia.

## Tránsito al planificador

La puerta copia escalares desde su trama en la pila de transición.
Creación, señalización, espera, cierre y consulta del reloj se difieren.
CPU conserva la continuación de la puerta y el planificador recupera
el CR3 del kernel y el préstamo de RSP0 antes de ejecutar el trabajo.
La espera puede ceder el procesador mientras ese contexto está aparcado.
Al entregar el resultado, el planificador reinstala la raíz y la pila del
proceso. La puerta vuelve a Ring 3 con `IRETQ` y los registros acordados.

La tabla de handles distingue identidades y eventos. El último cierre
destruye el evento bajo la raíz del kernel. Si la tabla rechaza la
apertura tras crear un evento, el Executive revierte la reserva.
El cierre automático de referencias ocurre antes de publicar el estado
terminal, también ante excepciones del proceso. La tabla sigue siendo
privada y su hilo de usuario es único. El kernel concede referencias a otros procesos al iniciar en el
[hito 41](milestone-41.md). Las esperas indefinidas de usuario quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas cubren tipo, permisos, límite, adopción fallida
y liberación tras la última referencia. En QEMU, el PE de usuario comprueba
la señal retenida y su restablecimiento, la copia de solo espera, el error
de tipo y el desbordamiento del plazo. Mide con el reloj monotónico una
espera de 20 ms. La sonda MASM comprueba registros generales, flags,
x87 y SSE al volver de esa espera.

La prueba llena la tabla, comprueba el error de una apertura más y cierra
los eventos adicionales. Una salida normal deja un evento pendiente y
otra instancia recibe un fallo de página con un evento abierto. El runner
exige `PROCESS:EVENTS:OK` y la recuperación de las cuentas de memoria
y recursos de los procesos.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel, 19
arranques con eventos, 46 casos de fallo y nueve perfiles gráficos.
También pasaron clang-format, clang-tidy y las pruebas hospedadas
con ASan y UBSan.
