# Lúmira Shell — Especificación visual y funcional

Versión de referencia: **0.8**. Documento destinado a guiar una futura implementación nativa del escritorio, no una especificación del kernel.

## 1. Dirección visual

**Objetivos:** interfaz seria, estable, técnica, minimalista y claramente propia. El wallpaper proporcionado por el usuario es el elemento expresivo; las ventanas actúan como herramientas y no compiten visualmente con él.

**Evitar:** efectos de cristal líquido, desenfoque excesivo, docks flotantes decorativos, slogans, tarjetas promocionales, gradientes arbitrarios sobre las aplicaciones, superficies de transparencia intensa y animaciones llamativas por defecto.

**Aplicar:** superficies mates y opacas, líneas de separación de 1 px, radio de 4–8 px, tipografía Segoe UI Variable / sistema, espacio entre controles medido, animaciones discretas de 150–180 ms (configurables), contraste de foco visible, iconografía lineal.

## 2. Paleta

| Token | Oscuro | Notas |
|---|---|---|
| Fondo de ventana | `#1B1E2D` | Opaco |
| Barra de sistema | `#171B29` | Opaco |
| Superficie secundaria | `#222637` | Paneles y barras |
| Superficie de selección | `#2B2E40` | Hover o activo |
| Borde | `#40465F` | Divisiones sutiles |
| Texto principal | `#E9EBF7` | Alto contraste |
| Texto secundario | `#A9B0C8` | Metadatos |
| Texto terciario | `#7F88A3` | Etiquetas secundarias |
| Acento Iris | `#9AA7FB` | Selección, foco y acciones primarias |
| Acento Violeta | `#B3A0EC` | Alternativa |
| Acento Azure | `#83BAFE` | Alternativa |
| Acento Mint | `#86C6C9` | Alternativa |

Paleta derivada visualmente de las zonas violeta/azul del fondo `Default.png`; se escogieron tonos ligeramente desaturados para evitar fatiga y competir menos con la imagen.

El tema claro se modela con las variables en `styles.css` bajo `data-theme="light"`.

## 3. Composición

- **Barra superior:** 43 px, nombre y marca a izquierda, espacios de trabajo 01–03, estado discreto y reloj a derecha. Sin texto publicitario en el centro.
- **Barra de tareas:** 55 px, anclada al borde inferior, aplicaciones reales abiertas y estado sin flotación decorativa.
- **Ventanas:** radio 8 px, borde 1 px, sombra contenida, título de 40 px, botones a la derecha, redimensionado por esquina inferior derecha.
- **Márgenes de ventana:** 8–12 px. Contenido denso y legible, con jerarquía de encabezados consistente.
- **Fondo:** `assets/wallpapers/Default.png`, mostrado con `background-size: cover`, centrado, sin modificar los píxeles originales. La atenuación es una capa opcional independiente.

## 4. Modelo de ventanas

- Abrir, enfocar, minimizar, restaurar, maximizar, cerrar.
- Arrastrar desde la barra de título y redimensionar en modo flotante.
- Ajuste al borde superior para maximizar; a los laterales para ocupar media pantalla.
- Modo mosaico automático con distribución adaptativa.
- Tres espacios de trabajo; cada ventana pertenece a uno.
- Vista de tareas con selección de ventanas.
- Preferencias de modo flotante/mosaico y visuales persistentes cuando el navegador permite almacenamiento local.

**Implementación nativa futura:** definir interfaces Black Boxes `IWindowManager`, `ICompositor`, `IDisplayManager`, `IInputManager`, `IThemeProvider`, `IShellService`, sin exigir estas denominaciones concretas al código C. El contrato público debe describir operaciones, datos y errores; no debe filtrar estructuras privadas.

## 5. Aplicaciones y contratos de experiencia

| App | Funcionalidad real en prototipo | Destino nativo |
|---|---|---|
| Explorador | Árbol de datos simulado; navegar, crear, renombrar, copiar, eliminar, buscar | VFS/NTFS por handles, Mount Manager y ACL |
| Terminal | Parser local, comandos sobre el mismo árbol | Sesión de procesos, shell nativo, tuberías y consola |
| Editor | Edición de texto y guardado en árbol local | I/O Manager y APIs de archivos |
| Procesos | Gráficas ilustrativas y control de ventanas del prototipo | Contadores reales del kernel y Process Manager |
| Discos | Volúmenes simulados | Storage Manager, GPT/MBR, NTFS y controladores |
| Imágenes | Visualización del fondo del usuario | Biblioteca de imagen y gestor de recursos |
| Navegador | Documentación offline `lumira://` | Motor web integrado o navegador de terceros adaptado |
| Configuración | Cambio de tema, fondos y comportamiento de ventanas | Servicio de configuración, usuarios y política |

La demo utiliza **datos simulados**; cualquier implementación nativa debe reemplazarlos por servicios reales y nunca etiquetar una función simulada como operativa.

## 6. Navegación y accesibilidad

- Tab, Intro, Esc, Ctrl + K y accesos rápidos documentados en README.
- Foco visible por teclado.
- Animaciones desactivables mediante `reduced-motion`.
- Densidad normal/compacta.
- Traducción futura a configuración de DPI lógico y escalado por monitor, con renderizado vectorial de texto/iconos.
- No asumir que esta demo implementa lector de pantalla completo, HDR, VRR o administración real de GPU.

## 7. Recursos y branding

- Wallpaper: `assets/wallpapers/Default.png` (proporcionado por el usuario; derechos reservados salvo licencia explícita del autor).
- Logotipo: `assets/lumira.svg` (concepto funcional de L con acento geométrico, incluido bajo MIT).
- No se incluyen fuentes de terceros ni recursos de empresas competidoras.

## 8. Criterios de aceptación para futuras maquetas

1. El escritorio aparece sin texto promocional superpuesto al wallpaper.
2. Fondo, ventanas, sistema de barras y menús son legibles a 1080p y 4K.
3. Una ventana puede moverse, minimizarse, maximizarse, cerrarse y organizarse.
4. Crear un archivo en terminal lo hace visible en Explorador y editor.
5. Las preferencias tienen efecto directo y las opciones simuladas se identifican como tales.
6. Ningún control visual promete controlar hardware sin implementación real.
7. El código puede abrirse sin conexión a Internet y sin paquetes externos.

## 9. Ampliación 0.8: pantallas administrativas

La versión 0.8 añade perfiles, bloqueo/cambio de usuario y nueve aplicaciones de administración; también amplía Configuración con categorías de cuentas, redes, audio, energía, dispositivos, permisos, aplicaciones, actualizaciones, idioma y región.

Principios nuevos:

- **Fidelidad de interfaz sin falsa funcionalidad:** un control simulado debe indicar claramente que no modifica el host.
- **Un único estado por recurso:** Wi-Fi o firewall no pueden tener un estado distinto en Configuración y en el panel especializado.
- **Black boxes para el sistema futuro:** cada panel consume contratos de servicio; no lee estructuras internas de drivers ni del kernel.
- **Distinguir diseño y realidad:** una pantalla técnica con texto «NVIDIA», «NTFS» o «Secure Boot» no demuestra que exista ese controlador o subsistema.
- **Datos por sesión:** los nombres de usuario, roles y carpetas son simulados. La maqueta no promete una protección que aún no aplica.

## 10. Geometría de ventanas 0.8

El algoritmo anterior mezclaba dos pares de coordenadas: `PointerEvent.clientX/clientY` y la posición `x/y` de la ventana, sobrescribiendo las primeras antes de calcular el delta. Esto provocaba que la ventana se desplazase respecto al punto de clic.

El contrato corregido es:

```text
pointer_start = (clientX0, clientY0)
window_start  = (left0, top0, width0, height0)
delta         = pointer_now - pointer_start
window_now    = (left0 + delta.x, top0 + delta.y, width0, height0)
```

El cálculo se encapsula en `drag-math.js` para facilitar pruebas; `pointercapture` mantiene la continuidad del arrastre y se libera al terminar. La animación inicial se desactiva durante el arrastre para evitar transformaciones CSS concurrentes. La ventana se limita a un área que conserva el acceso a su cabecera.

**Regla futura para el compositor nativo:** el sistema de coordenadas del puntero debe ser consistente con el del gestor de ventanas y con los factores de escala DPI. La transformación pantalla→espacio lógico debe realizarse antes del cálculo de desplazamiento.
