# Hito 19 · Primera salida gráfica nativa

El arranque en QEMU dibuja una escena estática en el framebuffer entregado
por Limine. La escena toma de `Lumira_Shell_0.8/` la composición de barras,
la paleta oscura y las cotas de 43, 55 y 40 píxeles. El panel Pantalla usa
la resolución y profundidad del modo activo. [Referencia de la GUI](native-shell.md)

## Contrato entre módulos

| Módulo | Responsabilidad y errores |
|---|---|
| Adaptador de arranque | Copia la dirección física y el formato por valor en `BootInfo`. Si la dirección HHDM, el tamaño o las máscaras fallan, devuelve `BOOT_INVALID_FRAMEBUFFER` y conserva la salida anterior. |
| Core y VMM | El core comprueba que todas las páginas de la apertura pertenecen a rangos reservados de tipo framebuffer. VMM elige PAT WC y publica hojas RW/NX de 4 KiB. Un error aborta antes de activar una raíz parcialmente preparada. |
| Framebuffer | Calcula el tamaño completo a partir del paso de línea y la altura. Acepta RGB empaquetado de 24 o 32 bits, escala los canales al ancho de sus máscaras y conserva el padding al rellenar un rectángulo válido. Un descriptor o rectángulo inválido devuelve `false` antes de escribir. |
| Composición | Recibe un framebuffer prestado por el core. Dibuja barras, fondo, panel y texto. Para modos menores que 640 × 360 muestra un fondo sólido. Devuelve `false` si falla una escritura. |

El core reserva una apertura virtual de 256 MiB a partir de
`0xffffc50000000000` y comprueba el mapeo y la política WC de cada página.
El rango físico permanece reservado y el descriptor se conserva durante
la vida del kernel. El primer dibujado se hace en el BSP con la raíz
propia activa. La rutina MASM `x64_framebuffer_flush` ejecuta `SFENCE`
antes de emitir `FRAMEBUFFER:READY`. [Contrato de arranque](boot-contract.md) ·
[Memoria virtual](virtual-memory.md) ·
[Protocolo Limine fijado](https://github.com/Limine-Bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md)

## Verificación

Estos comandos corresponden al commit `4d2d999`. En versiones posteriores,
`-Capture` verifica la interacción completa. [Hito 20](milestone-20.md)

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La captura usa la imagen de arranque normal y espera `LUMIRA:BOOT:OK` tras
`FRAMEBUFFER:READY`. Una conexión QMP local solicita el screendump y el
verificador compara sus dimensiones con el diagnóstico serie. Comprueba
diez puntos en el fondo, el glifo, las barras y el panel. Guarda el PNG en
`build/reports/<variante>/` y el diagnóstico en `build/logs/<variante>/`.
Las pruebas hospedadas cubren formatos BGR de 24 bits y RGB de 10 bits
por canal, padding, máscaras inválidas, escrituras fuera del backing y
codificación PAT WC. Se comprobó también que cambiar un píxel de la captura
hace fallar el verificador. [Comando screendump de QMP](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html)

La escena verificada usa composición en CPU a 1024 × 768 y 32 bits.
El fondo es un degradado temporal. El fondo oficial, el teclado, el puntero,
las animaciones y el gestor de ventanas requieren sus propios consumidores
y pruebas. La aceleración por GPU y las pruebas en hardware físico siguen
pendientes.
