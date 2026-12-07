# Hito 47 · Vista de tareas

`Ctrl + Alt + Tab` y el botón de cuadrícula de cualquiera de las barras
abren o cierran la vista. Las tarjetas muestran las ventanas reales de
los tres espacios, agrupadas por espacio y ordenadas por aplicación.
Una tarjeta indica si la ventana está minimizada.

`Tab`, `Mayús + Tab` y las flechas recorren las tarjetas disponibles.
`Intro`, `Espacio` o un clic activan la elegida. Lúmira cambia de espacio
si hace falta y recupera la posición y el foco de la ventana.
`Esc` o el botón de cierre descartan la vista.

La vista usa el fondo oscurecido y las tarjetas de la maqueta. Las columnas
incluyen los espacios remotos y las ventanas minimizadas para localizarlos
sin cambiar primero de escritorio. Las tarjetas compactan su tipografía
y altura hasta el mínimo de 640 × 360 píxeles lógicos.

## Contratos de presentación

- La sesión toma una copia de las tareas al abrir la vista. Cada tarjeta
  identifica la ventana por espacio y número de instancia. Antes de
  activarla, la sesión comprueba que la instancia siga abierta.
- El puntero usa las cotas y las ventanas de la escena publicada. La
  vista absorbe los clics sobre el área de trabajo mientras quede
  visible, incluso si su cierre está pendiente de presentación.
- El compositor sombrea la parte dañada del área de trabajo con el
  90 % de opacidad de la maqueta y pinta las tarjetas sobre el resultado.
  Al cambiar la selección o el puntero repinta las tarjetas afectadas.
  La vista abre y cierra al instante. La restauración de una ventana
  minimizada reutiliza su transición y la preferencia de movimiento.
- El diagnóstico registra la apertura, el cierre, el número de tareas
  y la tarjeta seleccionada después de publicar la escena.

La vista agrupa hasta nueve ventanas de las tres aplicaciones integradas.
Las tarjetas muestran título y estado. Las miniaturas de ventanas quedan
pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada recorre una vista vacía, confirma el tamaño mínimo
con nueve tareas y comprueba la selección, el resaltado bajo el puntero
y el bloqueo de clics hacia ventanas cubiertas. También verifica la
recuperación del foco y la posición tras cambiar de espacio.

En QEMU, Pantalla está abierta en el espacio 01 y Configuración
minimizada en el 02. La prueba activa Pantalla con el teclado y
recupera Configuración con el ratón. El verificador compara el fondo
sombreado, los contornos de las tarjetas, los glifos acentuados y
el estado final. La captura termina en `-overview.png` y se exporta a
`build/reports/<toolchain>/<config>/`.

La matriz validó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques y 46 fallos controlados. Los nueve perfiles gráficos
verificaron 30 estados a 1024 × 768 o 1600 × 900. Se corrigieron
el enlace del módulo en las pruebas instrumentadas y el punto de clic
que tapaba un glifo en la captura al 200 %. La matriz se reanudó desde
los sanitizadores y completó los perfiles restantes. También pasaron
clang-format, clang-tidy, ASan y UBSan.
