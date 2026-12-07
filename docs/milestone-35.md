# Hito 35 · Ciclo de vida de procesos nativos

El Executive puede crear varias instancias de un mismo PE32+ fijo y distinguir
sus resultados por ID. Cada instancia tiene sus propias páginas, raíz de
usuario y pila. El gestor conserva el resultado hasta que el caller cierra
el proceso. La prueba se ejecuta en el BSP con el planificador existente.

## Contrato interno

`ProcessManager` toma prestados el heap, la arena y el planificador.
Usa el cargador para crear imágenes privadas. Sus operaciones se llaman desde un hilo del
BSP con IF=0. Los IDs son enteros no nulos, se asignan en orden creciente y
pertenecen a un gestor. Cerrar un proceso invalida su ID. Destruir un gestor
requiere haber cerrado todos sus procesos.

| Operación | Estado y propiedad |
| --- | --- |
| `process_create` | Valida y copia el PE. El proceso queda en `CREATED` y posee la imagen. El fichero se puede liberar al retornar |
| `process_start` | Reserva la pila de transición con guardas, crea el evento y encola un hilo. Publica `ACTIVE` al completar esas operaciones |
| `process_query` | Devuelve una copia de su estado y del resultado disponible |
| `process_wait` | Espera al estado terminal con un plazo monotónico. Un plazo agotado permite volver a esperar sin cambiar el proceso |
| `process_close` | Cierra un proceso creado o terminal y libera los recursos que posea. Un proceso activo o con una espera pendiente devuelve `PROCESS_BUSY` |

Si falla una asignación en el arranque, el proceso conserva su imagen e ID
en `CREATED` para permitir un reintento. La falta de memoria física o espacio
virtual se comunica como `PROCESS_NO_MEMORY`. Un fallo de invariantes de
propiedad o reclamación devuelve `PROCESS_CORRUPT` y requiere detener el kernel.

## Salida, fallo y espera

El scheduler ejecuta el hilo en la raíz privada y restaura el CR3 del kernel
al devolver el control. El gestor publica `EXITED` con el código de usuario,
`FAULTED` con el vector, error e instrucción, o `FAILED` si el planificador
rechaza ejecutar el contexto. El resultado de fallo conserva CR2 cuando
corresponde. El caller mantiene activo el desalojo del BSP durante la
ejecución de procesos. [Contrato del planificador](milestone-31.md)

Cada proceso admite un hilo bloqueado en espera. El hilo ejecutor publica
el resultado y señala el evento con IF=0. Mantiene IF=0 hasta que el
trampolín del planificador lo marca como terminado y cambia a otra pila.
El proceso conserva sus recursos hasta que el hilo que esperaba completa
su retorno. El resultado terminal puede consultarse varias veces mientras
el ID siga vivo.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke
.\tools\Run-Qemu.ps1 -Smoke -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

El smoke encola tres procesos antes de esperar. Dos ejecutan el mismo PE
en la misma base virtual. Cada uno comprueba la inicialización de sus
datos, escribe un patrón con su argumento y devuelve su código. La tercera
instancia toca la guarda inferior de su pila y debe terminar con un
`#PF` de lectura de usuario. El fallo queda en el resultado de su proceso.

La prueba rechaza un PE truncado, comprueba un plazo ya vencido,
cierra un proceso nunca iniciado y verifica que los IDs cerrados dejan
de resolverse. Ocupa temporalmente una arena de prueba para provocar falta
de espacio en `process_start`. Libera el bloqueo y ejecuta el mismo ID.
El kernel vuelve a medir las cuentas del PMM, el heap, la arena y el VMM
después de cerrar procesos y gestores.

La matriz completó 19 smokes de procesos, incluido el arranque con
32 CPU, 46 arranques de fallo y ocho perfiles gráficos. Verificó cinco
variantes PE32+ con MSVC, Clang e Intel. También pasaron clang-format,
clang-tidy y las suites hospedadas con ASan y UBSan.

El gestor tiene un hilo de usuario por proceso y se integra en el smoke.
La ejecución de procesos en AP, la cancelación activa, los hilos
adicionales y el Object Manager quedan pendientes. La salida por la ABI
nativa y las consultas de usuario se incorporaron en el [hito 37](milestone-37.md).
