# Hito 27 · Escala DPI del escritorio

La escala nativa aplica 100, 125, 150, 175 o 200 % a las cotas de la GUI
sobre el framebuffer activo. Las barras, el lanzador, los controles de
Pantalla, el puntero, las sombras y el desplazamiento de las animaciones
comparten la proyección a píxeles físicos. El ancho de Pantalla sigue
ocupando tres quintos del área disponible. El arrastre conserva el punto
de agarre y el compositor recorta el daño según la geometría presentada.
El compositor dibuja los bordes finos con un píxel físico.

Inter Regular se rasteriza durante la compilación. Las etiquetas usan
15, 19, 23, 26 o 30 px y las cifras de resolución 32, 40, 48, 56 o 64 px.
Las máscaras conservan antialias y el repertorio de acentos del atlas.
El panel Pantalla sigue mostrando la resolución física del framebuffer.
[Contrato de texto](milestone-23.md)

## Selección al arrancar

Limine puede entregar el bloque base EDID en el descriptor de framebuffer.
El adaptador verifica longitud, firma, versión y checksum, y copia las
dos dimensiones en milímetros a `BootInfo`. Un bloque inválido, ausente o
sin ambas dimensiones deja la escala automática en 100 %.
[Limine Framebuffer Feature](https://github.com/limine-bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md) · [VESA E-EDID A2](https://glenwing.github.io/docs/VESA-EEDID-A2.pdf)

Con ambas dimensiones el escritorio calcula DPI de cada eje a partir del
modo activo, elige el menor y redondea al escalón de 25 % más próximo
respecto a 96 DPI. Los porcentajes se limitan primero al intervalo
100–200 % y después al mayor escalón que deje un área lógica de
640 × 360. Un ajuste explícito evita el cálculo de DPI y conserva el
límite por área. [Referencia de 96 DPI](https://learn.microsoft.com/en-us/windows/win32/learnwin32/dpi-and-device-independent-pixels)

En Limine, `cmdline: desktop-scale=150 reduced-motion` combina ambos
ajustes. Los valores de escala válidos son 100, 125, 150, 175 y 200. El
último token válido tiene prioridad. Las capturas QMP de referencia
seleccionan 100 %. `-DesktopScale 0` permite comprobar la selección
automática desde QEMU. La escala se fija para el framebuffer del
arranque. Los cambios en caliente, la interfaz de configuración y el
uso simultáneo de varios monitores quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900 -DesktopScale 150
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900 -DesktopScale 200 -ReducedMotion
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -DesktopScale 0
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas cubren EDID válido, bloque truncado, checksum
inválido, proporción sin tamaño físico, preferencias combinadas y el
límite por área lógica. QMP recorre siete estados con teclado y ratón
por IRQ y verifica las muestras de geometría y de glifos. En el QEMU
de referencia, OVMF y Limine entregaron el framebuffer sin dimensiones
EDID y la selección automática usó 100 %. El cálculo con dimensiones
presentes quedó comprobado con datos sintéticos en el host.

La matriz completó 60 casos de arranque y fallo controlado, siete
perfiles gráficos, cinco verificaciones PE32+ sin imports y las
suites hospedadas con clang-tidy, ASan y UBSan. Las pruebas dirigidas
cubrieron también 125 %, 175 % y el ajuste de 200 a 150 % a 1024 × 768.
El PNG de referencia a 1600 × 900 y 100 % conserva el mismo SHA-256.
