# Hito 23 · Inter y texto UTF-8

El compositor dibuja los rótulos de Inicio y Pantalla con Inter Regular
4.1, una de las familias de la maqueta. La resolución y los bits por
píxel proceden del framebuffer. Se usan 15 px para etiquetas y 32 px
para la resolución. [Referencia del escritorio](native-shell.md)

## Contrato

`utf8_next` consume una secuencia de escalares en un intervalo de bytes
prestado. Devuelve cero si el intervalo está vacío o los argumentos son
inválidos. Una secuencia mal formada produce U+FFFD y consume la parte
válida más larga del comienzo de la secuencia, o un byte si no existe.
Se rechazan representaciones sobrelargas, sustitutos UTF-16 y escalares
mayores que U+10FFFF. [Unicode 16.0, §3.9](https://www.unicode.org/versions/Unicode16.0.0/core-spec/chapter-3/)

`text_measure` devuelve el avance horizontal en píxeles y `text_draw`
recibe una posición de línea base, un color RGB y un rectángulo de
recorte. Ambos consumen el mismo recorrido de glifos y admiten hasta
65 535 bytes por texto. El compositor conserva la propiedad de la
superficie. Las máscaras internas son inmutables. El framebuffer
mezcla la cobertura de ocho bits en los canales RGB del destino y
comprueba tamaños, recorte y ausencia de solapamiento.

El atlas cubre ASCII imprimible, Latin-1 a partir de U+00A0, puntos
suspensivos y U+FFFD. Las combinaciones que producen una letra de
Latin-1 se dibujan igual que la forma precompuesta. Para los escalares
sin glifo se usa U+FFFD. El motor actual mide y dibuja una línea de
izquierda a derecha. La normalización general, el ajuste entre pares
de glifos, la escritura bidireccional, las fuentes alternativas y la
escala DPI quedan pendientes.

## Compilación y procedencia

```powershell
conda run --no-capture-output -n osdev python -m pip install --only-binary=:all: --require-hashes -r tools/requirements-font.txt
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Test-Matrix.ps1 -IncludeIntel
```

El archivo `assets/fonts/inter/Inter-Regular.ttf` procede del ZIP
oficial Inter 4.1, cuyo SHA-256 es
`9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e`.
El generador comprueba el SHA-256 del TTF original
`40d692fce188e4471e2b3cba937be967878f631ad3ebbbdcd587687c7ebe0c82`
y usa Pillow 12.3.0 con FreeType. NMAKE guarda las tablas generadas en
`build/temp/<variante>/font/`. El PE incorpora las métricas y máscaras.
La imagen conserva la licencia SIL OFL 1.1 junto a `LUMIRA.EXE`. El
TTF y el rasterizador se usan durante la compilación.
[Inter 4.1](https://github.com/rsms/inter/releases/tag/v4.1) · [Inventario](../THIRD_PARTY_NOTICES.md)

## Verificación

El test hospedado cubre entradas UTF-8 inválidas, descomposición latina,
medición, cobertura fraccionaria, recorte y padding del framebuffer.
Se ejecuta también con ASan y UBSan. La prueba QMP compara todos los
píxeles de los rectángulos de glifos de «Lúmira», «Tamaño en píxeles» y
la resolución leída al arrancar, además de los siete estados de
interacción. Para «Tamaño en píxeles» la referencia usa la forma
precompuesta y el núcleo dibuja la cadena con marcas combinantes.

La matriz pasó 60 pruebas de arranque en QEMU, cinco verificaciones
PE32+ sin imports y tres perfiles gráficos. La captura de 1600 × 900
comparó 5112 píxeles en los rectángulos de los glifos.
