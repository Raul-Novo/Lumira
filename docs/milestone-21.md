# Hito 21 · Fondo oficial del escritorio

El perfil local usa `assets/wallpapers/Default.png`. La escena de arranque
conserva el diagnóstico estático. Al inicializar el escritorio interactivo,
el compositor centra y escala el fondo para cubrir el área completa. Aplica
el tinte de la maqueta, RGB `(5, 8, 24)` al 10 %. Al arrastrar y cerrar una
ventana se restaura el fondo en el área que queda descubierta.

## Contrato del recurso

1. `tools/stage_resources.py` copia el PNG y comprueba el SHA-256 del manifiesto.
   `Pack-Wallpaper.ps1` verifica la copia, abre el PNG con GDI+ en Windows y
   genera una versión BGR de 1920 × 1080 para la imagen de desarrollo. El
   original de 3840 × 2160 mantiene su encuadre y su hash.
2. El generador de ESP añade `WALLPAPR.BGR` y declara el módulo
   `lumira-wallpaper-v1` con el BLAKE2b del archivo. Limine verifica la huella
   al cargar el módulo. La integridad comprobada corresponde a la imagen
   local. [Configuración Limine fijada](https://github.com/Limine-Bootloader/Limine/blob/v12.9.6/CONFIG.md)
3. El adaptador de arranque copia los valores físicos de un módulo único.
   El core comprueba que las páginas estén reservadas como kernel o módulos
   y que queden fuera de la imagen PE. Valida el encabezado y establece una
   apertura dedicada a partir de `0xffffc60000000000` con hojas WB y RO/NX.
   Los bytes se conservan en las páginas físicas originales durante la vida
   del kernel. [Contrato de arranque](boot-contract.md) · [Memoria virtual](virtual-memory.md)
4. El formato contiene la firma ASCII `LWR1`, ancho y alto `uint32_t` en
   little-endian, y filas BGR24 consecutivas con origen superior izquierdo.
   Cada dimensión está entre 1 y 4096. El tamaño debe coincidir exactamente.
   El compositor obtiene una vista inmutable. La proyección usa vecino más
   cercano en el destino y conserva las máscaras RGB del framebuffer.

Si el módulo opcional falta o se rechaza por descriptor, rango o formato,
el escritorio usa el degradado diagnóstico. Si falla la instalación de
tablas, el arranque conserva la raíz anterior y se detiene con un diagnóstico.

## Compilación y verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -WithoutWallpaper
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La captura verifica el perfil configurado y compara 77 muestras de píxel
en siete estados. El verificador calcula, a partir del módulo, los colores
esperados en el recorte 4:3 y en las zonas restauradas tras mover y cerrar la
ventana. Las pruebas hospedadas comprueban etiquetas duplicadas, alineación
y desbordamiento del rango, truncamiento del recurso y recorte de la escritura.

El modo de referencia 1600 × 900 usa una ESP desechable con su resolución
solicitada y VGA con EDID para ese modo. Su framebuffer termina en mitad de
una página. El arranque exige cobertura de los bytes de píxel y comprueba
que ningún rango de otro tipo comparta las páginas de sus extremos. El
modo 1024 × 768 verifica el recorte; a 1600 × 900 el fondo mantiene todo su
encuadre 16:9. [Mapeo del framebuffer en Limine](https://github.com/Limine-Bootloader/Limine/blob/v12.9.6/common/protos/limine.c)

En una consola de desarrollo x64, `nmake /F Makefile WALLPAPER=0 image`
genera la ESP sin el recurso. La opción `-WithoutWallpaper` ejecuta el
mismo perfil mediante una imagen desechable independiente del artefacto
local por defecto. [Inventario de licencias](../THIRD_PARTY_NOTICES.md)
