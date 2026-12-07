# Hito 36 · Reloj UTC y calendario

Desde el hito 56, los relojes y el calendario usan el cliente nativo como
fuente principal. La proyección descrita aquí es el respaldo del kernel.
[Reloj de sesión](milestone-56.md)

Las barras superior e inferior muestran la hora y la fecha de la sesión.
Ambos relojes abren el calendario. También se puede abrir con Ctrl + Mayús + C.
El panel ordena la semana de lunes a domingo, destaca el día actual y permite
pasar de mes mediante los botones o las flechas izquierda y derecha. Esc y
un clic fuera del panel lo cierran. La apertura comparte la curva de 160 ms
de Inicio y respeta el ajuste de movimiento reducido.

## Fecha y actualización

El adaptador valida la respuesta opcional Date at Boot de Limine, copia el
timestamp Unix de la RTC y retira la referencia al cargador. El módulo de
tiempo civil admite fechas de 1970 a 9999 y expone la conversión gregoriana,
la geometría del mes y el cálculo del siguiente minuto por valor.
[Protocolo Limine fijado](https://github.com/limine-bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md#date-at-boot-feature)

La sesión proyecta el instante inicial usando el tiempo transcurrido desde
la inicialización de HPET. El compositor duerme sobre su evento de entrada
con un plazo en el próximo minuto o fotograma, el que venza primero.
Al vencer el minuto, vuelve a presentar ambos relojes. Un calendario abierto
sobre el mes actual sigue la fecha al cruzar de mes. Al explorar otro mes,
el panel conserva la selección hasta volver a la fecha actual.

La referencia de arranque tiene resolución de segundos y puede quedar
desfasada por el intervalo entre la lectura del RTC y la inicialización
de HPET. Este hito usa UTC. Las zonas horarias, los ajustes del reloj y la
sincronización posterior quedan pendientes. Si el firmware carece de una
fecha válida, ambas barras muestran guiones.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Capture -Resolution 1600x900 -ClockRollover
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas cubren el rango aceptado, el calendario gregoriano,
los cambios de año, los años 2000 y 2100, la navegación con teclado y ratón
y el cálculo del plazo en el cambio de minuto. QMP compara los píxeles de
ambos relojes, el día marcado, todos los días del mes, las celdas vacías
y el fondo al cerrar. El perfil de medianoche parte de un RTC fijado al
29 de febrero de 2024 y comprueba el 1 de marzo antes de inyectar más
entrada. Los informes de captura incluyen las imágenes
`*-calendar.png` y, para medianoche, `*-calendar-next-day.png`.
[Opciones de RTC de QEMU](https://www.qemu.org/docs/master/system/invocation.html)

La matriz completó nueve perfiles gráficos con 28 estados de calendario,
a 1024 × 768 y 1600 × 900. Pasaron 19 arranques de verificación y 46 de fallo,
incluido el smoke de 32 CPU. También pasaron clang-format, clang-tidy, ASan
y UBSan.
