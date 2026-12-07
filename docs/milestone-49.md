# Hito 49 · Redimensionamiento de ventanas

Arrastra la esquina inferior derecha de Pantalla, Configuración o
Información del sistema para cambiar su tamaño. La zona de agarre mide
17 × 17 píxeles lógicos y muestra un puntero diagonal. El arrastre conserva
la esquina superior izquierda y el desplazamiento del puntero dentro
del agarre. La ventana y su sombra permanecen en el área de trabajo.

El tamaño se conserva al minimizar, restaurar y cambiar de espacio durante
la sesión. Configuración ajusta el ancho y la zona interactiva de sus
controles. Información del sistema recalcula sus columnas y elige su
disposición compacta o extendida según la altura.

## Contratos de presentación

- La sesión posee el rectángulo de cada ventana. Comparte con el compositor
  la geometría de agarre y transforma la posición del puntero hacia las
  coordenadas de la ventana publicada. La ventana superior tiene prioridad
  dentro de su área visible.
- Pantalla y Configuración tienen un mínimo de 360 × 196 píxeles lógicos.
  Información del sistema pide 576 × 242 para sus tarjetas. Las cotas
  se ajustaron a los controles y a los tamaños de apertura de las
  aplicaciones nativas. Si el espacio disponible desde el ancla es menor
  por redondeo, manda el límite del área de trabajo.
- El último paquete de ratón puede aplicar movimiento y soltar el botón.
  Perder el estado de entrada o cambiar de espacio termina el gesto.
  La presentación repinta la unión de las extensiones antigua y nueva,
  incluidas sus sombras.
- El compositor reutiliza una superficie intermedia con las dimensiones
  del área de trabajo. Así también puede animar la restauración de una
  ventana que ocupa toda esa área. El coste adicional se reserva al iniciar
  el escritorio. El arrastre actualiza el rectángulo en memoria.
- `DESKTOP_WINDOW_RESIZE` indica un cambio de tamaño publicado. El diagnóstico
  `DESKTOP:WINDOW:SIZE` codifica el ancho de la ventana activa en los 32 bits
  altos y su altura en los 32 bits bajos.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada comprueba el puntero, los tamaños mínimos, el límite con
sombra, el repintado al encoger, el final de gesto y la restauración animada
de una ventana con el tamaño máximo.

QEMU ensancha Configuración y reduce su altura con un arrastre real de ratón
PS/2. Después minimiza la ventana, cambia de espacio y la restaura. El
verificador comprueba ambos bordes, la esquina de agarre, el fondo expuesto
y los glifos de Configuración antes y después de restaurar. La captura
`*-resize.png` se exporta a `build/reports/<toolchain>/<config>/`.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba y 46 fallos controlados. Los nueve perfiles
gráficos comprobaron 32 estados por ejecución entre 1024 × 768 y
1600 × 900. También pasaron clang-format, clang-tidy, ASan y UBSan.
La ejecución adicional a 1600 × 900 y 175 % completó esos mismos estados
y cubrió la quinta escala que ofrece el escritorio.
