# Hito 37 · ABI nativa v1 en Ring 3

Un PE32+ de Lúmira puede consultar la versión de la interfaz y su ID de proceso,
y entregar un código de salida de 64 bits al gestor. La interfaz usa escalares
de ancho fijo y devuelve un estado por operación. El BSP ejecuta los procesos
con el planificador y las raíces privadas existentes. La ABI se amplió
con handles en el [hito 38](milestone-38.md) y eventos en el
[hito 40](milestone-40.md).

## Contrato de usuario x86-64

El encabezado [native_calls.h](../include/lumira/native_calls.h) publica las
operaciones y los estados. El stub MASM de usuario se enlaza con cada PE32+
que lo consume. Recibe sus parámetros según la ABI Microsoft x64. El kernel
interpreta exclusivamente los dos escalares que el stub coloca en registros.

| Número en RAX | Operación | Argumento en RCX | Resultado con éxito |
| --- | --- | --- | --- |
| 0 | `LUMIRA_NATIVE_QUERY_VERSION` | 0 | RDX contiene la versión 1 |
| 1 | `LUMIRA_NATIVE_QUERY_PROCESS` | 0 | RDX contiene la identidad de la instancia actual |
| 2 | `LUMIRA_NATIVE_EXIT` | Código de 64 bits | El gestor publica `PROCESS_EXITED` con el código. La instrucción siguiente de usuario queda sin ejecutar |

`INT 80h` recibe el número completo de 64 bits. Si la llamada retorna,
`RAX` contiene el estado y `RDX` el resultado. Los estados son
`LUMIRA_NATIVE_OK` (0), `LUMIRA_NATIVE_NOT_IMPLEMENTED` (1) para un
número desconocido y `LUMIRA_NATIVE_INVALID_ARGUMENT` (2) para una
consulta con argumento distinto de cero. En los dos errores, RDX vale cero y
el proceso conserva su contexto. La versión identifica este contrato para
que las aplicaciones puedan consultar su compatibilidad. El ID es local
al gestor y deja de resolverse al cerrar el proceso.

La puerta preserva los demás registros generales, la pila, el RFLAGS
guardado por el procesador y el estado x87/SSE del usuario. El stub
`lumira_native_call` respeta el contrato de una función Microsoft x64.
`out_value` es opcional. Cuando se suministra, la aplicación debe
proporcionar una dirección escribible de usuario. El stub almacena el
resultado después de volver a Ring 3.

## Entrada al kernel y propiedad del contexto

Al instalar la IDT, CPU configura las dos puertas de software con DPL 0.
Con IF enmascarado y una raíz privada activa, el BSP presta `TSS.RSP0` a
la pila de transición con guardas del hilo. Habilita DPL 3 en la puerta
nativa mientras el hilo posee ese préstamo. Los programas de diagnóstico
sintéticos usan su puerta `INT 7Fh` en sus propios turnos. Al salir o
suspender el contexto, CPU restaura DPL 0 y recupera el RSP0 anterior.

La puerta de interrupción enmascara IF. El prólogo MASM guarda los registros
volátiles y x87/SSE, limpia DF, instala el estado x87/SSE de kernel y prepara
los 32 bytes de shadow space para C. El adaptador verifica el BSP, los
selectores, el vector y la ubicación de la trama en la pila prestada.
Una trama ajena viola una invariante del kernel y detiene la CPU.
El Executive recibe la identidad vinculada por el gestor, el número de
operación y el argumento. La llamada tiene coste acotado y se atiende con
IF enmascarado. La interfaz carece de punteros de usuario y de operaciones
que puedan bloquear.

El camino de retorno escribe los dos resultados en la zona salvada y usa
`IRETQ`. En la salida del proceso, CPU reanuda la continuación del planificador.
El planificador restaura el CR3 del kernel antes de devolver el resultado al
gestor. La aplicación se ejecuta con las restricciones de estado extendido ya
vigentes en el BSP. Las llamadas con buffers de usuario, los handles y la
ejecución de procesos en AP quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas cubren argumentos incorrectos, operaciones desconocidas
de 64 bits y códigos de salida extremos. En QEMU, dos instancias del PE
prueban las consultas, los errores recuperables y la preservación de
registros, flags y estado x87/SSE. Cada instancia incorpora su ID devuelto
por el kernel al código de salida. El gestor comprueba el código contra
el ID que le asignó. Una tercera instancia conserva la prueba de la guarda
de pila. Una cuarta intenta ejecutar `INT 7Fh` y obtiene `#GP` con el
índice de la IDT correspondiente. El runner exige `NATIVE:ABI:OK` y
`NATIVE:LEGACY_GATE:DENIED` además de los marcadores de ciclo de vida
y reclamación de recursos.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel. Pasaron
19 arranques con los dos marcadores nativos, incluido el de 32 CPU,
46 arranques de fallo y nueve perfiles gráficos. También pasaron
clang-format, clang-tidy y las pruebas hospedadas con ASan y UBSan.

Las instrucciones y formatos de la puerta y el retorno siguen el
[manual de Intel 64 e IA-32](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html).
El stub y el despacho en C siguen la
[convención de llamada x64 de Microsoft](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention).
