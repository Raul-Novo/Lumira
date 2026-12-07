# Hito 51 · Maximización y restauración de ventanas

El botón entre minimizar y cerrar alterna entre la ventana maximizada
y su geometría flotante. También se puede hacer doble clic en el título o
enfocar el botón con `Tab` y activarlo con `Intro` o `Espacio`.
El icono cambia de un cuadrado a dos cuadros superpuestos al maximizar.

Como en la maqueta, quedan 9 píxeles lógicos entre el marco maximizado y
cada borde del área de trabajo. El compositor recorta la sombra a esa área
y mantiene accesibles la barra superior y la barra de tareas.
La ventana maximizada mantiene su posición y su tamaño durante el arrastre
del título o de la esquina. El agarre de redimensionamiento queda oculto.

## Contrato de la sesión

- La sesión conserva el rectángulo flotante y un estado por ventana.
  Cada escena publicada usa la geometría que corresponde a ese estado.
  Minimizar, restaurar y cambiar de espacio conservan ambos datos.
- El doble clic exige dos pulsaciones cortas sobre el título de la misma
  instancia. Se confirma al soltar por segunda vez, con un intervalo
  máximo de 500 ms y una tolerancia de 4 píxeles lógicos por eje. Al superar
  esa tolerancia, el gesto pasa a ser un arrastre en modo flotante.
- Maximizar y volver a flotante son cambios inmediatos de geometría, como
  en la maqueta. Recuperar una ventana minimizada en cualquiera de los dos
  modos reutiliza la animación de apertura y respeta el movimiento reducido.
- El daño gráfico cubre la geometría anterior y la nueva. La sesión solo
  publica `DESKTOP_WINDOW_MAXIMIZED` o `DESKTOP_WINDOW_FLOATING` después de
  presentar la transición.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada recorre el botón, el foco por teclado y el doble
clic. Comprueba los arrastres mientras la ventana está maximizada,
el límite de tiempo del doble clic y la recuperación del tamaño flotante
después de minimizar y cambiar de espacio.

QEMU maximiza Configuración tras redimensionarla, la minimiza y restaura
desde la barra de tareas y vuelve a flotante con el doble clic. El
verificador comprueba ambos modos de geometría, los márgenes, el icono,
las barras, la ausencia del agarre y los glifos acentuados. La captura
`*-maximized.png` se exporta a `build/reports/<toolchain>/<config>/`.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba y 46 fallos controlados. Los nueve perfiles
gráficos comprobaron 35 estados por ejecución en modos de 1024 × 768 o
1600 × 900. También pasaron clang-format, clang-tidy, ASan y UBSan.

## Repintado del fondo

En Debug al 200 %, QEMU podía saltarse el fotograma intermedio de
apertura de Configuración tras activar las animaciones. El repintado
del fondo ahora avanza por cada fila con un cociente y un resto
acumulado. Mantiene el muestreo por vecino más cercano de cada píxel
y evita dividir por cada columna. Los canales de ocho bits se empaquetan
directamente.

La prueba del framebuffer comprueba el aumento y la reducción desde un
recorte parcial, incluidos los píxeles de la fila fuera del recorte.
Con el fondo oficial, QEMU a 1600 × 900 completó los 35 estados en
Debug al 200 % con cuatro CPU y en Release al 175 % con animaciones.
El repintado también pasó las pruebas con ASan y UBSan.
