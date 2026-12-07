# Hito 39 · Espacios de trabajo

El [hito 43](milestone-43.md) amplía la implementación inicial a varias ventanas
por espacio. Este documento recoge el comportamiento del hito 39.

El escritorio de Lúmira arranca en el espacio 01. Los tres botones de la
barra superior, o `Ctrl + Alt + 1`, `2` y `3`, seleccionan un espacio.
El botón activo usa el fondo y acento de la maqueta. Los botones inactivos
responden al puntero. Las cotas de la barra y la tipografía Inter de 11 px
lógicos se ajustan a la escala elegida por el escritorio.

Cada espacio puede conservar una ventana de Pantalla, Configuración o
Información del sistema. Al volver se recuperan la página, su posición y
el foco del control. Cambiar de espacio cierra Inicio y Calendario y
termina un arrastre en curso. Una ventana recuperada aparece en su posición
final. Las nuevas aperturas conservan las animaciones y el ajuste de
movimiento reducido se aplica a toda la sesión.

## Contratos

- El controlador PS/2 entrega Alt izquierdo y derecho como teclas físicas del
  set 2. La sesión reconoce el acorde con Ctrl y un dígito entre 1 y 3. La
  composición de texto español sigue usando el mismo traductor.
- La sesión posee el estado de las ventanas. La escena activa se presta al
  compositor y las otras ventanas quedan guardadas en sus respectivos
  espacios. El compositor y la detección de clic comparten los mismos
  rectángulos escalados.
- El daño por cambio incluye los botones afectados y las zonas de las
  ventanas saliente y entrante. La notificación del espacio activo se emite
  tras presentar el cambio. Un fallo de presentación conserva el estado que
  ya está en pantalla.
- Los espacios duran lo que dure la sesión de escritorio y admiten una ventana
  por espacio. El apilamiento y el traslado de ventanas entre espacios forman
  parte de la evolución del compositor.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada comprueba las cotas escaladas, las teclas Alt, el
resaltado al pasar el puntero, la cancelación del arrastre, la conservación
del foco y la recuperación tras rechazar una presentación. La prueba QEMU
arrastra Pantalla en 01, abre Configuración en 02 y visita el espacio 03
vacío. Comprueba en píxeles el indicador activo y la ventana restaurada al
volver a cada espacio. El cierre por teclado confirma que Configuración
conservó su foco. El runner exporta una captura que termina en
`-workspace.png`.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques, 46 casos de fallo y nueve perfiles gráficos. Los nueve
recorrieron 02 → 03 → 01 → 02 a 1024 × 768 o 1600 × 900, con escalas
entre 100 % y 200 %, y verificaron sus capturas. Pasaron clang-format,
clang-tidy, ASan y UBSan.
