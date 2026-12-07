# Hito 29 · Control de movimiento en el escritorio

Inicio ofrece **Pantalla** y **Configuración**. La primera vista de
Configuración reproduce el control de movimiento de Accesibilidad de la
maqueta `Lumira_Shell_0.8`, con los colores del tema oscuro, un interruptor
de 40 × 23 píxeles lógicos e Inter en los tamaños de pantalla activos.
Pantalla sigue leyendo la resolución del framebuffer.

- `Ctrl + Espacio` abre Inicio. `Tab` alterna entre Pantalla y Configuración.
- `Intro` o `Espacio` abre la opción enfocada. También se puede hacer clic.
- En Configuración, «Reducir animaciones» recibe el foco al abrir. `Tab`
  alterna con el botón de cierre. `Intro`, `Espacio` y el puntero permiten
  activar los controles. `Esc` cierra Inicio o la ventana activa.

## Contrato

La sesión recibe Tab y las demás teclas como eventos PS/2 normalizados.
Los estados de pulsación se limpian si el transporte emite `INPUT_RESET`.
Cada pulsación activa el control una vez, incluso si llegan códigos de
repetición. El compositor dibuja la selección y el foco. El puntero usa
la misma geometría escalada y la posición de la última presentación.

La opción se conserva al cerrar la ventana y durante toda la sesión.
`reduced-motion` en Limine o `-ReducedMotion` en el runner fija el valor
inicial. Activarla termina la apertura en curso en el siguiente fotograma
y las siguientes aperturas de Inicio y de ventana se presentan de inmediato.
Restaurar el movimiento aplica a las aperturas posteriores. Se reserva
una capa de animación reutilizable al arrancar, incluso con el movimiento
reducido. Si la capa falta, la sesión presenta directamente y el control
indica que las animaciones no están disponibles.

La vista usa la única ventana que admite ahora la sesión. El cambio aún
vive en memoria y su valor se reinicia al arrancar. La persistencia por
cuenta y las interfaces para lectores de pantalla quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900 -DesktopScale 200 -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas cubren Tab en el decodificador, la repetición de
teclas, el foco, la finalización de una apertura en curso, el clic y la
reapertura. El recorrido de QMP cambia la opción por teclado y por ratón,
reabre Inicio y Configuración tras cada cambio, y distingue las
presentaciones inmediatas de las animadas. La verificación de scanout
compara ambos estados del interruptor, el foco y los glifos de
«Configuración» y «Reducir animaciones». La captura generada termina
en `-accessibility.png` y muestra la opción activada.

La matriz completó 65 escenarios de arranque y fallo en QEMU y siete
perfiles gráficos con cambio de preferencia y reapertura. Cada perfil
comprobó 10 estados de scanout, 97 píxeles de composición y cinco
rótulos UTF-8. Las pruebas dirigidas a 125 % y 175 % completaron la
cobertura de los cinco escalones DPI. Pasaron las cinco verificaciones
PE32+ sin imports, clang-format, clang-tidy y las suites hospedadas
con AddressSanitizer y UndefinedBehaviorSanitizer.
