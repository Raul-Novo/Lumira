# Hito 32 · Búsqueda en Inicio

Inicio usa el campo de búsqueda y las tarjetas de aplicaciones de la
maqueta local `Lumira_Shell_0.8`. El catálogo nativo contiene **Pantalla**
y **Configuración**, las dos vistas que el escritorio puede abrir.
La búsqueda compara un fragmento con el nombre o la descripción. Ignora
mayúsculas, tildes de las vocales y la diéresis de la u, y conserva la
distinción entre n y ñ. El texto se muestra en Inter con los acentos
introducidos.

- `Ctrl + Espacio` o un clic en Inicio abre la búsqueda con la consulta vacía.
- `Tab`, `Mayús + Tab` y las flechas recorren los resultados.
- `Intro` o un clic abre el resultado. Con cero coincidencias se muestra un
  mensaje y la búsqueda permanece abierta.
- `Retroceso` elimina el último carácter. `Esc` cierra el lanzador.

## Entrada y presentación

El decodificador PS/2 entrega posiciones de teclas del set 2. La sesión
conserva modificadores y estado de composición. El mapa español admite
letras, dígitos, espacios, ñ y la tecla muerta de acento agudo y diéresis.
Retroceso cancela un acento pendiente o borra un escalar completo.
[Distribución española](https://learn.microsoft.com/en-us/globalization/keyboards/kbdsp) · [Entrada PS/2 de QEMU](https://github.com/qemu/qemu/blob/master/hw/input/ps2.c)

El editor admite hasta 48 bytes UTF-8 y conserva secuencias completas al
insertar y borrar. El compositor mide en el atlas escalado y mantiene
visible el final de la consulta. El clic usa los resultados de la última
imagen presentada. La transición del lanzador y el movimiento reducido
se aplican también al panel de búsqueda.

La búsqueda usa el catálogo de vistas incorporadas. La búsqueda de archivos
requiere el VFS, y el soporte de aplicaciones instaladas requiere el cargador
y el registro de aplicaciones.

## Verificación

Las pruebas hospedadas cubren decodificación set 2, Ó con Bloq Mayús, Ñ
con Mayús, composición de ü, borrado de un carácter de dos bytes, límites
del buffer, coincidencias vacías, navegación y actualización de la escena.

QMP escribe «Resolución» con Mayús y la tecla de acento, prueba una consulta
sin coincidencias y corrige el texto. Abre Pantalla con Intro y después
Configuración con un clic en otra búsqueda. El verificador compara quince
estados, 148 muestras y diez rótulos UTF-8 del framebuffer real. El runner
guarda la consulta acentuada en el PNG que termina en `-search.png`.
[Referencia QMP](https://www.qemu.org/docs/master/interop/qemu-qmp-ref.html)

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La matriz superó 65 escenarios de arranque y fallo y siete perfiles
interactivos con búsqueda a 1024 × 768 y 1600 × 900. Los recorridos
adicionales a 125 % y 175 % completaron los cinco escalones DPI. Pasaron
cinco verificaciones PE32+ sin imports, clang-tidy, clang-format y
las suites hospedadas con ASan y UBSan.
