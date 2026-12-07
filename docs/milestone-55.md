# Hito 55 · Mosaico automático por espacio

El control `FLOTANTE` o `MOSAICO` de la barra superior indica y cambia el
modo del espacio visible. `Ctrl + Alt + F` hace lo mismo por teclado.
El estado se conserva al cambiar de espacio durante la sesión.

## Distribución y entrada

- Una ventana ocupa el área de trabajo con el margen de maximización.
  Dos comparten una fila. Tres usan una cuadrícula de dos columnas con
  un hueco de ocho píxeles lógicos, como en la demo. Las ventanas visibles
  se ordenan por apertura para que cambiar el foco conserve su posición.
- Si Información del sistema requiere más ancho, puede ocupar la fila
  inferior completa. Se prueban filas de ancho completo si la cuadrícula
  queda pequeña. Si ninguna distribución respeta los tamaños mínimos, la
  ventana enfocada ocupa el área y las demás siguen accesibles desde la
  barra de tareas y con `Alt + Tab`.
- Abrir, cerrar, minimizar y restaurar cambian el conjunto de ventanas.
  El mosaico se recalcula al presentar la escena. El botón de maximizar
  amplía temporalmente una ventana y permite volver a la cuadrícula.
  Arrastrar el título o la esquina conserva la geometría del mosaico.
- Cada ventana conserva sus coordenadas, tamaño y estado flotante,
  maximizado o ajustado. Al salir del modo se recuperan esos valores.
  Las aperturas y restauraciones conservan la preferencia de movimiento.
  El compositor recorta sombras y animaciones al espacio de cada pieza.

El modo se guarda durante la sesión. Las preferencias por cuenta y los
controles de Configuración y del centro de control quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -CpuCount 4
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -CpuCount 4 -Resolution 1600x900
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada cubre las dimensiones impares, la fila ancha, la
alternativa de filas y la conservación del modo y del rectángulo flotante.
QEMU abre Pantalla, Configuración e Información del sistema en el espacio
03, minimiza y restaura la tercera ventana y comprueba el modo al cambiar
de espacio. Compara los bordes y los rótulos rasterizados de cada distribución
y la geometría flotante después de pulsar el control. La captura
`*-tiling.png` queda en `build/reports/<toolchain>/<config>/`.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba, 46 fallos controlados y trece perfiles gráficos.
Doce perfiles verificaron 48 estados cada uno. El de 1024 × 768 al 150 %
verificó 42 estados con el mosaico compacto. También pasaron clang-format,
clang-tidy, ASan y UBSan.
