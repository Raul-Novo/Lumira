# Lúmira Shell 0.8 — referencia visual y funcional

**Maqueta de escritorio interactiva para el diseño de Lúmira.** Se abre sin instalar dependencias: contiene HTML, CSS, JavaScript y los recursos necesarios. No es un sistema operativo, ni modifica Windows, ni consulta el hardware real.

![Escritorio de Lúmira](preview.png)

## Instrucciones

1. Extrae el ZIP completo.
2. Abre `index.html` en Edge, Chrome o Firefox. No abras únicamente el HTML desde dentro del ZIP: primero extrae los archivos para que pueda cargar sus scripts, CSS y el fondo.
3. Opcionalmente pulsa **F11** para visualizar la maqueta a pantalla completa.
4. Abre el lanzador en la esquina inferior izquierda o pulsa `Ctrl + Espacio`.
5. Pulsa el avatar **R** de la esquina superior derecha para abrir el menú de usuario y probar el bloqueo/cambio de sesión.

No necesita Node, un servidor web, Python ni conexión a Internet. Se recomienda un navegador de escritorio reciente con JavaScript y `localStorage` habilitados; algunas configuraciones `file://` o de navegación privada no permiten la persistencia.

## Qué ha cambiado desde 0.7

- **Corregido el arrastre de ventanas:** se conservan las coordenadas iniciales del clic dentro de la barra de título. La ventana ya no salta a la posición del cursor. Se ha corregido también el cálculo de redimensionado.
- El algoritmo de geometría se ha aislado en `drag-math.js`, con pruebas automáticas en `tests/drag-math.test.js`.
- **Perfiles y sesiones:** cuentas locales de demostración, creación de usuarios, conmutación de sesión, bloqueo y cierre de sesión conceptual. Sin contraseñas ni autenticación real.
- Nuevos paneles: **Usuarios, Redes, Dispositivos, Servicios, Aplicaciones/paquetes, Seguridad, Actualizaciones, Eventos, Información del sistema**.
- Configuración mucho más extensa: **Cuentas, Red, Dispositivos, Pantallas, Sonido, Energía, Privacidad, Aplicaciones, Actualizaciones, Región e idioma**, además de los paneles anteriores.
- Estado compartido en la maqueta: cambiar una opción en Configuración puede reflejarse en su panel asociado. Los cambios de servicios, dispositivos, paquetes y preferencias generan entradas de eventos.
- Registro de eventos con filtro y exportación a JSON.
- Flujo de revisión e instalación de **actualizaciones de ejemplo** y catálogo de paquetes **simulado**.
- Documentación de pantallas, interacciones y correspondencia con la arquitectura nativa de Lúmira.

## Aplicaciones que puedes abrir

| Aplicación | Acciones en la maqueta |
|---|---|
| Explorador | Navegar por unidades ficticias `C:` y `D:`, crear, renombrar, copiar, pegar y borrar carpetas/documentos |
| Terminal | Comandos virtuales como `help`, `dir`, `mkdir`, `cat`, `touch`, `whoami`, `services`, `packages`, `users` |
| Editor | Editar y guardar documentos del filesystem virtual |
| Procesos | Estadísticas ilustrativas, lista de ventanas y cierre de apps de la maqueta |
| Discos | Ver unidades y particiones ficticias, ir al Explorador |
| Imágenes | Ver el fondo original y aplicarlo |
| Navegador | Navegar por documentación `lumira://` sin motor web real |
| Configuración | Aspecto, escritorio, pantallas, accesibilidad, cuentas, red, dispositivos, audio, energía, privacidad y más |
| Usuarios | Crear perfiles, abrir pantalla de cambio de usuario y eliminar perfiles no activos |
| Redes | Activar/desactivar interfaces ficticias y probar diagnóstico ilustrativo |
| Dispositivos | Consultar categorías y habilitar/deshabilitar entradas de ejemplo |
| Servicios | Arrancar/detener servicios no protegidos en el modelo local |
| Aplicaciones | Modificar el catálogo de paquetes de ejemplo, sin instalar software real |
| Seguridad | Opciones de firewall, protección y permisos de cámara/micrófono/ubicación, sin efecto sobre el host |
| Actualizaciones | Comprobar y aplicar una actualización totalmente simulada; historial |
| Eventos | Ver eventos de operaciones de la maqueta, filtrar y exportar a JSON |
| Información del sistema | Resumen de la arquitectura **objetivo** de Lúmira (no detección del equipo) |

El menú Inicio puede desplazarse verticalmente para mostrar las aplicaciones añadidas. Las categorías de Configuración también tienen desplazamiento propio.

## Cuentas y persistencia

Por defecto aparecen **Raúl** (administrador) e **Invitado** (usuario estándar). El menú de avatar de la barra superior da acceso a cuentas, bloqueo, cambio de usuario y cierre de sesión.

Este prototipo **no almacena contraseñas**. El cambio de usuario modifica el perfil visual, la ruta personal del explorador y la terminal, pero no implementa ACL, seguridad efectiva, cifrado o aislamiento real entre perfiles. Es una representación funcional para diseñar la experiencia.

Los estados se almacenan en `localStorage` cuando el navegador lo permite. Para restaurar la demostración, entra en Configuración → Sistema → **Restaurar datos de demostración**. Se eliminan las preferencias y los datos virtuales de la maqueta. No afecta a ningún archivo de Windows.

## Atajos

| Atajo | Acción |
|---|---|
| `Ctrl + Espacio` | Lanzador de aplicaciones |
| `Ctrl + K` | Paleta de comandos |
| `Ctrl + Alt + T` | Terminal |
| `Ctrl + Alt + 1/2/3` | Cambiar de escritorio virtual |
| `Ctrl + Alt + F` | Alternar mosaico / flotante |
| `Ctrl + Alt + Tab` | Vista de tareas |
| `Ctrl + S` (editor) | Guardar documento |
| `Esc` | Cerrar panel o vista de tareas |
| Doble clic en la barra de título | Maximizar/restaurar |
| Arrastrar hacia bordes | Ajustar a media pantalla o maximizar |
| Clic derecho en el escritorio | Menú contextual |

Algunos atajos pueden ser interceptados por el navegador o el sistema operativo anfitrión.

## Filosofía visual

- Interfaz **mate, opaca y técnica**, sin estilo «liquid glass».
- Paleta grafito/azul/violeta basada en el fondo aportado por el usuario.
- Barra de sistema y barra de tareas integradas, sin dock flotante.
- Ventanas contenidas, jerarquía legible y animaciones discretas.
- Modo flotante, mosaico automático, tres escritorios y vista de tareas.
- **Ningún texto promocional sobre el fondo.**

`assets/wallpapers/Default.png` se ha incluido **sin alterar sus píxeles**.

## Pruebas de geometría

Las funciones puras de arrastre y redimensionado no necesitan navegador y pueden probarse con Node.js:

```powershell
node --test .\tests\drag-math.test.js
```

También puede comprobarse la sintaxis de JavaScript:

```powershell
node --check .\app.js
node --check .\drag-math.js
```

En `docs/QA_CHECKLIST.md` hay una lista de comprobación manual para abrir paneles y validar interacciones.

## Estructura

```text
Lumira_Shell_0.8/
├── index.html
├── styles.css
├── app.js
├── drag-math.js
├── assets/
│   ├── lumira.svg
│   └── wallpapers/Default.png
├── docs/
│   ├── SHELL_DESIGN.md
│   ├── SCREEN_CATALOG.md
│   ├── NATIVE_MAPPING.md
│   └── QA_CHECKLIST.md
├── tests/
│   └── drag-math.test.js
├── preview.png
├── preview-workspace.png
├── LICENSE
├── CHANGELOG.md
└── README.md
```

## Estado, límites y licencias

La simulación no incluye kernel C23/MASM, PE32+, NTFS real, driver NVIDIA, GPU nativa, gestión de particiones, conexión de red real, firewall de host, autenticación, permisos de sistema, instalación de aplicaciones, servicios del sistema ni actualizaciones reales. No utilices documentos virtuales como única copia de información importante.

El código fuente original de la maqueta se entrega bajo MIT; consulta `LICENSE`. El fondo de pantalla proporcionado por el usuario conserva sus derechos y **no se presupone que esté licenciado bajo MIT**. No se incluyen tipografías externas ni librerías de terceros.
