# Hito 45 · Minimización y restauración

El [hito 47](milestone-47.md) permite recuperar una ventana minimizada
desde la vista de tareas de cualquier espacio.

El botón «−» del título y el botón activo de la barra de tareas minimizan
la ventana. Con el teclado, `Tab` recorre los controles y `Intro` o
`Espacio` activan el que tiene el foco. La ventana visible siguiente
recibe el teclado. `Alt + Tab` recorre las ventanas visibles del espacio.

El botón de una ventana minimizada sigue en la barra y presenta un
subrayado más oscuro. Pulsarlo o abrir la misma aplicación desde Inicio
recupera la posición y el control enfocado. La restauración trae al frente
la misma ventana con una transición de 170 ms. Con movimiento reducido se
presenta al instante.

## Contratos de sesión y composición

- La sesión conserva cada ventana como una entrada de su espacio, con su
  identidad, geometría, posición en la pila, control enfocado y estado de
  minimización. La composición omite las ventanas minimizadas. La barra
  sigue usando todas las entradas del espacio activo en orden de catálogo.
- El puntero usa la escena presentada y las mismas cotas que el compositor.
  Las ventanas minimizadas quedan fuera de la zona de clic, del foco y de
  las acciones sobre la ventana activa.
- La minimización repinta la zona ocupada por la ventana, su sombra y la
  barra de tareas. La restauración reutiliza la superficie de transición.
  Si la presentación falla, se conserva la escena que el usuario veía.
- El diagnóstico escribe `DESKTOP:WINDOW:MINIMIZE` o
  `DESKTOP:WINDOW:RESTORE` tras publicar el cambio. `DESKTOP:WINDOW:COUNT`
  cuenta las ventanas sin minimizar del espacio visible.

La barra muestra las tareas del espacio actual. La vista global de tareas,
el botón de maximizar y el redimensionamiento quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada mueve una ventana, fuerza un fallo de presentación,
la minimiza y verifica que el puntero y Esc la ignoran. Al restaurarla
comprueba la posición, el foco y un fotograma intermedio. También prueba
el cierre de una ventana visible que tiene una minimizada por delante
en la pila, la reapertura desde Inicio con movimiento reducido y el
control de minimizar por teclado.

QEMU pulsa el botón del título, cambia de espacio y recupera la ventana
desde la barra de tareas. Comprueba el color del indicador, la posición
recuperada, el texto acentuado, el glifo y el modo de animación. Las capturas
terminan en `-windows-minimized.png` y `-windows-unminimized.png`
bajo `build/reports/<toolchain>/<config>/`.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques y 46 fallos controlados. Los nueve perfiles gráficos
verificaron 27 estados a 1024 × 768 o 1600 × 900 y escalas entre el
100 % y el 200 %. Pasaron clang-format, clang-tidy, ASan y UBSan.
