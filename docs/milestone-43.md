# Hito 43 · Ventanas por espacio de trabajo

El [hito 45](milestone-45.md) añade minimización y restauración a la pila
descrita aquí.

Cada espacio conserva hasta tres ventanas, una por aplicación del catálogo local.
Inicio coloca una nueva ventana en cascada dentro del área útil. Si la aplicación
ya está abierta en ese espacio, Inicio recupera su ventana y conserva la
posición. Un clic en una parte visible, un clic en su botón de la barra de
tareas o `Alt + Tab` cambia el foco. Arrastrar un título trae al frente la
ventana seleccionada. Esc o el botón de cierre cierran la ventana elegida y
devuelven el foco a la siguiente. Inicio y Calendario conservan la prioridad
de Esc cuando están abiertos.

La barra de tareas muestra las ventanas del espacio activo en el orden del
catálogo. El subrayado distingue la ventana activa. Las etiquetas se dibujan
con Inter a 11 píxeles lógicos. El botón «Sistema» usa un título abreviado para
que quepa en la barra a partir de 640 píxeles lógicos de ancho.

## Contratos

- La sesión del BSP posee los tres conjuntos de ventanas. Cada uno conserva
  el orden de atrás hacia delante, la posición, el foco del control y la
  transición de cada ventana. La última ventana recibe el teclado.
- La composición recibe una copia de las ventanas del espacio activo y dibuja
  en el mismo orden. El puntero recorre la escena publicada en orden inverso.
  La sesión valida el identificador antes de aplicar un clic para que una
  acción pendiente corresponda a la misma instancia visible.
- Cada apertura tiene su propio tiempo de inicio. El compositor reutiliza
  una superficie intermedia por ventana y mezcla la opacidad de cada grupo
  contra las capas ya compuestas. Cambiar de espacio cancela el arrastre y
  deja las ventanas de ese espacio en su posición final.
- El daño de cada ventana cubre sus límites previos y nuevos, incluida la
  sombra. Un cambio de orden, apertura, cierre o espacio también repone la
  barra de tareas y las zonas que quedan expuestas. Una presentación fallida
  conserva la escena publicada y permite reintentar.
- La sesión escribe el número de ventanas visibles como `DESKTOP:WINDOW:COUNT`
  después de presentar un cambio. `DESKTOP:WINDOW:FOCUS` indica un cambio de
  orden dentro del mismo espacio.

Las ventanas pertenecen a las tres aplicaciones integradas. La minimización,
el redimensionamiento, el traslado entre espacios y las superficies de
procesos de usuario siguen pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada cubre una presentación rechazada, el apilamiento y las
animaciones simultáneas, el foco mediante teclado y ratón, el arrastre de una
ventana parcialmente cubierta y la recuperación de posición y orden. La
prueba QEMU abre dos ventanas en el mismo espacio, activa la del fondo desde la
barra, cambia de espacio, vuelve y cierra la ventana activa. El verificador
mide los bordes, el subrayado y las máscaras de texto UTF-8. La captura
`-windows.png` se exporta a `build/reports/<toolchain>/<config>/`.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel, 19 arranques
positivos y 46 fallos controlados. Verificó 25 estados del escritorio en cada
uno de los nueve perfiles gráficos a 1024 × 768 o 1600 × 900, con escalas del
100 % al 200 %. Pasaron clang-format, clang-tidy, ASan y UBSan.
