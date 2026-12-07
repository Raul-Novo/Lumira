# Hito 34 · Información del sistema

«Información del sistema» se abre desde Inicio, mediante una búsqueda o
seleccionando la tercera aplicación. La ventana toma de la maqueta la
tarjeta de identidad, las tres tarjetas de resumen y la cuadrícula de
detalles. El nombre que muestra es «Lúmira». Las notas de tarjeta y sus
títulos usan Inter Regular en 11 y 22 píxeles lógicos, con glifos
españoles del atlas UTF-8 existente.

## Datos de la sesión

El core copia la topología que ya comprobó el arranque SMP. El número
incluye al BSP y cuenta procesadores lógicos inicializados. Para el modelo
del BSP, MASM lee las hojas extendidas de CPUID si están disponibles.
El core recorta espacios y sustituye bytes ajenos a ASCII imprimible.
Si la CPU carece de una cadena, la ventana muestra «Modelo no disponible».
La GUI copia este snapshot al iniciar la sesión.
[Manual de arquitectura Intel](https://cdrdv2-public.intel.com/868137/325462-089-sdm-vol-1-2abcd-3abcd-4.pdf)

La memoria indica los MiB utilizables al arrancar, redondeados hacia
abajo desde el mapa validado. Las pantallas con espacio para la cuadrícula
amplia muestran también cuántos rangos contenía ese mapa. La resolución,
el formato RGB y los bytes por línea salen del modo del framebuffer.
El paso de fila incluye el relleno que el modo reserva.

La ventana tiene una cota de 780 × 590 píxeles lógicos y se ajusta al área
de trabajo cuando el modo o la escala reducen el espacio disponible.
El diseño compacto mantiene a la vista el modelo de CPU, la memoria y
el modo gráfico. La composición usa la apertura de ventana de 170 ms,
el ajuste de movimiento reducido y el arrastre por título. El control de
cierre recibe el foco inicial. Se puede cerrar con Intro, Esc o clic.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 4 -MemoryMiB 128
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -CpuCount 1 -MemoryMiB 512 -DesktopScale 200 -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada abre el panel desde la tercera tarjeta en el
viewport mínimo, comprueba su geometría, la composición de la apertura
y el cierre desde el foco. QMP filtra «sistema», confirma la transición
según la preferencia de movimiento y captura el panel abierto y cerrado.
El verificador usa el log de arranque y la configuración de la VM para
cotejar los valores de CPU, RAM y vídeo. Comprueba las máscaras de texto
de Inter y que la zona que ocupaba la ventana vuelve a mostrar el fondo.

La matriz completó 65 arranques y ocho perfiles de escritorio. Los
perfiles verificaron 17 estados por captura a 1024 × 768 y 1600 × 900,
con escalas de 100, 125, 150 y 200 %. La máscara de identidad exige
que el texto termine en «Lúmira». La captura anterior al cambio de
nombre se usó para comprobar que el verificador rechaza un sufijo.
Los perfiles adicionales de 128 y 512 MiB mostraron 66 y 450 MiB
utilizables, respectivamente. Pasaron clang-format, clang-tidy, ASan
y UBSan.

La vista actual describe el arranque y el modo de presentación activo.
El inventario completo de dispositivos y la actualización dinámica de
hardware requieren los futuros servicios de la instalación.
