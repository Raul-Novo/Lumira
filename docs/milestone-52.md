# Hito 52 · Servicio de reloj en el arranque normal

Lúmira arranca `clock-service.exe` en Ring 3 desde el módulo
`lumira-clock-service-v1`. El reloj recibe la referencia Unix del
arranque y consulta el tiempo monotónico del kernel usando la ABI v8.
Calcula el minuto UTC con la misma biblioteca civil que usa el escritorio.
El escritorio conserva el reloj del kernel como fuente para su calendario.
Desde el hito 54, el perfil normal toma la muestra a través de un segundo
proceso Ring 3. La consulta directa se usa con imágenes que solo incluyen
el módulo del servicio. [Cliente y reconexión](milestone-54.md)

## Contrato de IPC

- El servicio tiene un identificador de 64 bits definido en
  `include/lumira/clock_service.h`. Cada petición consiste en entregar el
  extremo de envío de un canal de respuesta a su buzón.
- El reloj devuelve un minuto Unix de 64 bits y cierra su extremo.
  `LUMIRA_CLOCK_SERVICE_NO_UTC` indica una referencia ausente o fuera del
  intervalo civil soportado. El receptor posee su extremo desde la creación
  del canal hasta el cierre.
- `process_offer_service` permite que un cliente de confianza del kernel
  entregue su extremo al proceso activo. Si el buzón ya tiene un extremo,
  devuelve `PROCESS_BUSY` y conserva la propiedad del llamador.
  Un cliente nativo necesita una autorización del mismo gestor mediante
  `process_allow_service`. El supervisor es el cliente del arranque normal.

## Supervisión

El supervisor ejecuta una petición real de hora al arrancar cada instancia
y registra el minuto devuelto. Espera la terminación en el planificador y
recupera el proceso, su imagen privada y su buzón. Tras una terminación o
un fallo recuperable de lanzamiento, espera 250 ms antes del siguiente
intento. El límite es de tres intentos por arranque del sistema. Un PE
inválido detiene los intentos de inmediato. El bucle del escritorio recoge
la pila del supervisor una vez terminado.

Una imagen antigua sin módulo de reloj sigue arrancando con la fuente
del kernel. Una respuesta inicial ausente se diagnostica después de
dos segundos. La recuperación de procesos que siguen activos y dejan de
responder requiere un mecanismo de cancelación.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -CpuCount 4
.\tools\Run-Qemu.ps1 -Capture -ClockServiceProfile Exiting -ReducedMotion
.\tools\Run-Qemu.ps1 -Capture -ClockServiceProfile Absent -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La lectura de la ESP verifica el ejecutable y su hash. Las pruebas
hospedadas comprueban la propiedad del extremo si el buzón está lleno
y el cierre de un extremo pendiente. QEMU compara cada respuesta con
el RTC del invitado. El perfil `Exiting` instala en una imagen desechable
la variante que responde y termina. Comprueba tres PID distintos, las
tres salidas, el cierre del supervisor y la interacción del escritorio.
El perfil `Absent` verifica el calendario y el escritorio sin el módulo.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba, 46 fallos controlados y once perfiles de
escritorio. También pasaron el análisis estático y las pruebas con ASan
y UBSan.
