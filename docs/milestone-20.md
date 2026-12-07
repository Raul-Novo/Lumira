# Hito 20 · Primer escritorio interactivo

El escritorio nativo arranca en la imagen normal de QEMU Q35. Para abrir
la ventana Pantalla, pulsar `Ctrl + Espacio` y `Enter`, o clicar Inicio y
Pantalla. La ventana muestra el modo de vídeo activo. Se puede arrastrar
desde el título y cerrar con el control X. `Esc` cierra Inicio.

## Detección y entrada

Antes de sustituir CR3, el core lee la FADT mediante el lector ACPI acotado.
Exige una tabla única, de tamaño suficiente y con checksum válido. Solo
inicializa el 8042 cuando la FADT anuncia su presencia. Si falta la capacidad
o se rechaza el dispositivo, el arranque conserva la escena estática y deja
un diagnóstico serie. [ACPI 6.6, IA-PC Boot Architecture](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html)

El controlador configura el teclado en set 2 sin traducción y el ratón en
modo estándar de tres bytes. Valida ACK, autoprueba e identificador del ratón.
Las esperas de inicialización tienen límites de tiempo y de lecturas. Se
mantienen deshabilitadas IRQ1 e IRQ12. El BSP sondea hasta 64 bytes al despertar
con el temporizador del APIC. El lector conserva por separado los prefijos del
teclado y los paquetes del ratón. Un error de paridad o de recepción descarta el
paquete parcial y cancela teclas retenidas y arrastres. Se admite el botón
principal y el subconjunto de teclas que usa el escritorio inicial.

## Composición

La sesión gráfica es propiedad del BSP. Recibe eventos de teclado y puntero
por valor. Calcula el estado visible y conserva el punto de agarre dentro del
título durante un arrastre. La posición de la ventana se limita al área entre
las barras. Al llegar el puntero a un extremo se recorta su figura.

El core asigna una superficie intermedia con el mismo formato que el
framebuffer. Cada lote de eventos produce un rectángulo que cubre las áreas
anteriores y nuevas afectadas. El compositor redibuja sus capas dentro de ese
rectángulo. Antes de escribir, valida capacidad, formato, geometría y ausencia
de solapamiento entre la superficie y el framebuffer. Presenta los bytes de
píxel sin modificar el padding. Ejecuta `SFENCE` antes de publicar el nuevo
estado por serie. Una presentación rechazada conserva la imagen anterior.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture
.\tools\Test-Matrix.ps1 -IncludeIntel
```

El ensayo QMP inicia la imagen normal a 1024 × 768, inyecta el atajo y
`Enter`, arrastra 96 píxeles a la derecha y 64 hacia arriba, y cierra la
ventana. Después repite la apertura con clics en Inicio y Pantalla. Verifica
77 muestras de píxel en siete capturas, incluido el fondo restaurado tras
el movimiento. El PNG del arrastre queda en
`build/reports/<variante>/qemu-256-smp4-display.png`. Las pruebas hospedadas
ejercitan FADT ausente y corrupta, paquetes intercalados y desbordados,
clipping, arrastre a los límites, recuperación ante pérdida de entrada y
rechazo de buffers solapados. [Referencia QMP](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html)

La entrada comprobada es PS/2 en QEMU. Quedan pendientes IRQ de dispositivos,
USB HID, hardware físico, varias ventanas, el fondo oficial y las
transiciones animadas de la maqueta.
