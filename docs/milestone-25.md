# Hito 25 · Transiciones del escritorio nativo

Inicio y Pantalla se abren con las mismas curvas, duraciones y
desplazamientos declarados en `Lumira_Shell_0.8/styles.css`.

| Superficie | Duración | Curva | Posición y escala iniciales |
| --- | --- | --- | --- |
| Inicio | 160 ms | `cubic-bezier(.2,.8,.2,1)` | +8 px en Y |
| Pantalla | 170 ms | `cubic-bezier(.2,.7,.1,1)` | +7 px en Y, escala 0,992 |

Ambas aperturas parten de opacidad cero y terminan opacas. El módulo de
movimiento busca el valor de la curva Bézier para la fracción de tiempo
transcurrida. Usa punto fijo, redondea a píxeles físicos y obtiene el
tiempo del reloj monotónico HPET. El temporizador del planificador vuelve
a activar el bucle del escritorio durante la apertura incluso si el
usuario no mueve el puntero. [CSS Easing Functions](https://www.w3.org/TR/css-easing-1/#cubic-bezier-easing-functions)

El compositor conserva la geometría lógica y la última presentación.
Calcula el daño con las dos posiciones, dibuja cada capa en una
superficie temporal compacta y la mezcla con el escritorio. La escala
muestrea un píxel fuente por cada píxel de destino. La sombra visible se
divide en zonas disjuntas para mezclar cada píxel una vez. Si la presentación falla,
la geometría publicada permanece asociada al fotograma anterior.
La detección de clics usa la geometría que se ve. Agarrar el título
mientras se abre Pantalla deja la ventana opaca y conserva la posición
del puntero en la barra. Cerrar Inicio o Pantalla es inmediato.

## Movimiento reducido

Arrancar con `cmdline: reduced-motion` en la entrada Limine, o usar
`-ReducedMotion` con `Run-Qemu.ps1`. El escritorio presenta cada
apertura directamente y prescinde de la superficie temporal. Si esa
superficie no cabe durante un arranque normal, el escritorio usa la
misma ruta directa. El ajuste se aplica al arranque actual. La preferencia
persistente y su control en la interfaz quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900 -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

Las pruebas hospedadas comprueban valores de la curva a tiempo fijo,
píxeles de una presentación intermedia, la sombra y el área sin tinta,
la cancelación, el recorte y el arrastre. QMP abre Inicio y Pantalla con
teclado y puntero, espera el final de cada apertura y verifica las
capturas. El invitado emite `FRAME` tras presentar el primer fotograma
de opacidad parcial. En el perfil reducido, QMP verifica las mismas
acciones y capturas con cero fotogramas intermedios.

La matriz pasó 60 casos de arranque, cinco verificaciones PE32+ sin
imports, clang-tidy, ASan, UBSan y cuatro perfiles gráficos. Las capturas
finales de 1600 × 900 de los dos modos tienen el mismo SHA-256.
