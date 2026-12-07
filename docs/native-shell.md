# GUI nativa de Lúmira

La copia local `Lumira_Shell_0.8/` es la referencia visual y funcional del
escritorio. `preview.png` muestra la composición del escritorio vacío y
`preview-workspace.png` muestra el apilamiento de ventanas, los indicadores
de la barra de tareas y los avisos. `docs/SCREEN_CATALOG.md` de la maqueta
recoge las pantallas y sus estados. `docs/DESIGN_TOKENS.json`, `styles.css`
y `app.js` definen cotas, estilos y comportamiento. Para una transición
concreta se compara con la duración y la curva de la implementación web.

## Aspecto y comportamiento

El tema oscuro usa grafito con acentos azul y violeta, superficies mates,
iconos lineales y foco visible. A escala de referencia, la barra superior
mide 43 px, la inferior 55 px y la barra de título 40 px. El fondo original
se muestra centrado y cubre el área disponible. Se conserva el archivo
`assets/wallpapers/Default.png` con sus derechos propios. La copia de la
maqueta tiene el mismo SHA-256 que el recurso principal.

El escritorio ya ofrece Inicio con búsqueda de aplicaciones y tres espacios
de trabajo. La barra superior indica el espacio activo. Los clics y
`Ctrl + Alt + 1–3` cambian de espacio. Cada espacio conserva el orden, el
tamaño, la posición y el foco de sus ventanas. `Alt + Tab`, los botones de
la barra de tareas y un clic en la parte visible de una ventana permiten traerla al
frente. Reabrir una aplicación desde Inicio activa su ventana en el mismo
espacio. [Ventanas y espacios de trabajo](milestone-43.md)
El botón «−» del título o un clic en la tarea activa minimizan la ventana.
Su botón sigue disponible en la barra del espacio. Pulsarlo o abrir la
misma aplicación desde Inicio la restaura. La restauración conserva el foco,
reutiliza la animación de apertura y respeta el movimiento reducido.
[Minimización y restauración](milestone-45.md)

La vista de tareas se abre desde ambas barras o con `Ctrl + Alt + Tab`.
Cada columna presenta las ventanas reales de un espacio, incluidas las
minimizadas. El puntero y el teclado permiten activar una tarjeta y
cambiar al espacio correspondiente. [Vista de tareas](milestone-47.md)

La esquina inferior derecha permite redimensionar las ventanas flotantes.
El puntero indica con una flecha diagonal dónde iniciar el arrastre. La
ventana conserva su esquina superior izquierda y la aplicación ajusta el
contenido al nuevo tamaño. Se conserva la geometría al minimizar o cambiar
de espacio. [Redimensionamiento de ventanas](milestone-49.md)

El botón central de la barra de título y el doble clic en el título alternan
entre maximizar y volver al tamaño flotante. Con el control enfocado,
`Intro` y `Espacio` también lo activan. La ventana maximizada conserva el
margen de 9 píxeles lógicos de la maqueta y el acceso a ambas barras.
[Maximización y restauración](milestone-51.md)

Al arrastrar por el título, la guía violeta muestra dónde quedará la ventana
al soltar. El borde superior maximiza y los laterales ocupan media área de
trabajo. Arrastrar una ventana fuera de su mitad recupera el tamaño flotante.
[Ajuste a los bordes](milestone-53.md)

`Ctrl + Alt + F` o el control de modo de la barra superior activa el mosaico
del espacio actual. El escritorio recoloca las ventanas visibles al abrir,
minimizar, restaurar o cerrar una ventana. Volver al modo flotante recupera
su tamaño, posición y colocación anteriores. [Mosaico automático](milestone-55.md)

El diseño incluye el menú contextual, el centro de control, las
notificaciones y los flujos de bloqueo y sesión.
El teclado y el puntero comparten un modelo de foco.
La preferencia de movimiento reducido conserva los mismos resultados de
interacción con animación reducida o inmediata.

## Tipografía y modos de pantalla

La maqueta prioriza Segoe UI Variable, Segoe UI, Inter y Arial para la
interfaz, y Consolas para texto monoespaciado. El escritorio usa Inter Regular
4.1, incluida en esa pila, a 11 píxeles lógicos para notas, 15 para etiquetas,
22 para títulos y valores de tarjeta y 32 para la resolución en Pantalla.
Cada escala tiene glifos rasterizados a su tamaño físico.
El compositor comparte las métricas de avance entre la medición y el dibujo.

El texto acepta UTF-8 y compone los acentos, la diéresis y la eñe cubiertos
por el atlas. QEMU comprueba los píxeles de «Lúmira», «Tamaño en píxeles» y
la resolución actual. Ambas imágenes de referencia miden 1600 × 900. QEMU
verifica ese modo y mantiene 1024 × 768 para regresión. El compositor,
las animaciones y la detección de clics proyectan las mismas cotas lógicas
a píxeles físicos. El panel Pantalla conserva los valores físicos del modo
activo. La familia monoespaciada y los pesos adicionales siguen pendientes.
[Contrato de texto](milestone-23.md) · [Escala DPI](milestone-27.md)

## Datos de la instalación

- La sesión y la cuenta activas determinan el avatar, los permisos y las
  carpetas personales. El gestor de sesiones informa cuándo puede cambiarse,
  bloquearse o cerrarse una sesión.
- Explorador, Editor y Terminal usan el mismo sistema de archivos. Los
  volúmenes, rutas, tamaños y fechas proceden de los archivos y dispositivos
  que Lúmira haya enumerado.
- Procesos, Dispositivos, Redes, Discos e Información del sistema presentan
  inventario y métricas de los subsistemas correspondientes. En QEMU
  reflejan el equipo virtual visible para Lúmira.
- Configuración, Servicios, Aplicaciones, Actualizaciones, Seguridad y
  Eventos muestran el estado que devuelven sus servicios. La interfaz
  distingue carga, falta de datos, errores y operaciones sin soporte.
  El reloj se alimenta del servicio de hora de la instalación.

Las cuentas, nombres de archivos, unidades y configuraciones de la demo
forman parte de sus datos de prueba. Las pantallas nativas consultan los
contratos del sistema para resolver esos valores.

## Primer hito gráfico

La escena de arranque es estática. Las tres barras usan las cotas de la
maqueta y el panel informa de la resolución y profundidad reales. El fondo
provisional se dibuja en CPU. El framebuffer se mapea y valida en la raíz
definitiva. QEMU captura la escena y verifica las dimensiones y colores
esperados. [Hito gráfico](milestone-19.md)

El escritorio inicial muestra Inicio y un puntero. `Ctrl + Espacio` o un
clic abre el lanzador. La consulta filtra el catálogo disponible. Se puede
abrir un resultado con `Intro` o un clic. El título conserva el punto de agarre durante el arrastre. El botón de
cierre devuelve la zona al fondo. El compositor actualiza los rectángulos
afectados en una superficie intermedia. El teclado y el ratón PS/2
alimentan el escritorio mediante I/O APIC. En reposo, el escritorio
espera el evento de entrada del planificador. [Hito interactivo](milestone-20.md) · [Entrada por IRQ](milestone-26.md)

El escritorio local ya presenta el fondo oficial con recorte centrado
`cover` y el tinte oscuro de la maqueta. El degradado queda disponible en el
perfil sin el recurso. [Fondo oficial](milestone-21.md)

La apertura nativa de Inicio dura 160 ms, con opacidad de 0 a 1 y
desplazamiento vertical de 8 px a 0, usando `cubic-bezier(.2,.8,.2,1)`.
La de ventana dura 170 ms, con opacidad de 0 a 1, desplazamiento de 7 px
a 0 y escala de 0,992 a 1, usando `cubic-bezier(.2,.7,.1,1)`. El cierre
es inmediato. `-ReducedMotion` inicia la sesión con aperturas inmediatas.
[Implementación y pruebas de las transiciones](milestone-25.md)

Inicio incluye Configuración, que abre Accesibilidad con «Reducir animaciones»
en foco. `Tab` cambia la selección de Inicio y el foco de los controles en
Configuración. `Intro`, `Espacio` o un clic alternan el ajuste. La sesión lo
aplica de inmediato y lo conserva al volver a abrir la ventana.
Quedan pendientes las superficies por aplicación, las preferencias
persistentes por cuenta y una API de accesibilidad para tecnologías de
asistencia.
[Control de movimiento](milestone-29.md)

El lanzador filtra Pantalla, Configuración e Información del sistema por
nombre o descripción.
La búsqueda conserva la grafía que escribe el usuario y compara sin
mayúsculas ni tildes en las vocales. El teclado español compone las
vocales acentuadas y la diéresis e inserta la eñe. Las flechas y Tab
recorren los resultados. El campo recupera una consulta vacía al abrir.
[Búsqueda de Inicio](milestone-32.md)

Los relojes de la barra superior y la barra de tareas muestran la hora y la
fecha UTC. Un clic en cualquiera de ellos o Ctrl + Mayús + C abre el calendario.
Se puede recorrer por meses mediante sus controles o las flechas izquierda y
derecha. Esc cierra el panel. El calendario destaca el día actual y usa la
misma transición y preferencia de movimiento que Inicio.
Las muestras UTC del cliente Ring 3 pueden despertar el escritorio en reposo.
El reloj del kernel proporciona UTC hasta la primera muestra y cuando caduca.
[Reloj y calendario](milestone-36.md) · [Reloj de sesión](milestone-56.md)

Información del sistema usa la tarjeta de identidad y la cuadrícula de la
maqueta. Muestra los procesadores lógicos inicializados, la marca del
procesador, la memoria utilizable y las propiedades del framebuffer.
El diseño compacto conserva los valores principales cuando la altura
disponible limita la ventana. [Panel de información](milestone-34.md)

El kernel conserva C23 y MASM. Los componentes gráficos pueden usar C, Rust
u otro lenguaje adecuado a sus dependencias y cadena de herramientas.
La frontera entre los módulos gráficos y los servicios del sistema usa
contratos públicos pequeños. Los consumidores reciben datos y resultados,
con permisos, y el compositor recibe superficies e instrucciones de
presentación.
