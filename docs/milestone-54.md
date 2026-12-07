# Hito 54 · Cliente nativo del reloj y reconexión

El arranque normal carga `clock-client.exe` y `clock-service.exe` como
procesos PE32+ independientes en Ring 3. El cliente recibe un permiso
para descubrir el reloj en el gestor de la sesión y un extremo de envío
para entregar sus muestras al supervisor. El intercambio utiliza la ABI v8.

## Alcance del permiso

- `process_allow_service` vincula un cliente en estado `CREATED` con una
  instancia que ya existe. La vinculación y cada permiso emitido retienen
  referencias independientes al buzón, incluso después de que este se cierre.
- `process_allow_service_reconnect` autoriza un nombre del mismo gestor.
  Se puede conceder antes del primer arranque del servicio. Cada apertura
  correcta devuelve un permiso nuevo para la instancia activa en ese momento.
  Un permiso emitido conserva su buzón original cuando el servicio se reinicia.
- La falta de autorización produce `ACCESS_DENIED`. Una autorización sin
  instancia activa produce `TARGET_CLOSED`. El BSP serializa la búsqueda y la
  retención del buzón antes de devolver el handle. Las aplicaciones en Ring 3
  solo pueden abrir nombres que el lanzador les haya autorizado.

## Intercambio y supervisión

El cliente abre el servicio, crea un canal para la respuesta y transfiere el
extremo de envío. Cierra el permiso y recibe el minuto Unix o el valor que
indica falta de una referencia UTC. Comprueba el rango civil, libera el extremo
de recepción y entrega el valor al supervisor. Ambos ejecutables comparten el
punto de entrada MASM y conservan la convención Microsoft x64.

El cliente toma una muestra por segundo. Ante una espera vencida, un buzón
ocupado o un servicio cerrado, reintenta tras 100 ms y abre un permiso nuevo.
Se retira después de veinte fallos consecutivos. Durante los plazos, espera
en el planificador. El supervisor recoge el cliente cuando termina y mantiene
el límite de tres arranques del reloj. El calendario todavía se alimenta del
reloj del kernel. Queda pendiente publicar las muestras y la disponibilidad
al escritorio, así como cancelar un servicio bloqueado que siga activo.

El hito 56 añadió una marca monotónica al informe del cliente y conectó
esas muestras al escritorio. El informe escalar conserva su uso diagnóstico.
[Reloj de sesión](milestone-56.md)

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -CpuCount 4
.\tools\Run-Qemu.ps1 -Capture -ClockServiceProfile Exiting -ReducedMotion -CpuCount 4
.\tools\Run-Qemu.ps1 -Capture -ClockServiceProfile Legacy -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba de la ESP contrasta el contenido y el hash de ambos módulos.
La prueba hospedada cubre la reversión de la asignación del permiso, el
intervalo sin servicio y la apertura después del reemplazo. También
comprueba que el handle anterior sigue apuntando al buzón cerrado. QEMU
compara las respuestas con el RTC virtual. En `Exiting`, el mismo PID de
cliente obtiene la única respuesta de cada una de tres instancias del
reloj. El supervisor recoge los cuatro procesos y el escritorio sigue
respondiendo. `Legacy` conserva la consulta directa y `Absent` prueba el
escritorio sin módulos de reloj.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba, 46 fallos controlados y trece perfiles de
escritorio. También pasaron ocho pruebas de imagen, el análisis estático,
ASan y UBSan.
