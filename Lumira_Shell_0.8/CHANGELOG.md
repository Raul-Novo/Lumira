# Historial de Lúmira Shell

## 0.8 — Más superficies de sistema y corrección de ventanas

### Corregido
- Cálculo del punto inicial al arrastrar una ventana: conserva el offset relativo entre cursor y esquina de la ventana.
- Redimensionado: utiliza delta del cursor respecto al inicio y no mezcla coordenadas de pantalla y geometría de ventana.
- Restablecimiento: borra ahora todos los estados de la versión 0.8, incluidos cuentas, servicios y catálogo.

### Añadido
- Nueve nuevos paneles de administración: Usuarios, Redes, Dispositivos, Servicios, Aplicaciones, Seguridad, Actualizaciones, Eventos e Información del sistema.
- Perfiles de sesión, bloqueo, cambio de cuenta y gestión de perfiles de demostración.
- Preferencias de sistema compartidas entre los paneles de Configuración y las aplicaciones relacionadas.
- Catálogo de LPM, servicios no críticos controlables y dispositivos habilitables; todos simulados.
- Registro de acciones con exportación JSON, historial de actualización ilustrativa.
- Nuevas categorías de Configuración de usuario, hardware, red, sonido, energía, privacidad y mantenimiento.
- `drag-math.js` con pruebas de regresión automatizadas.
- Catálogo de pantallas y correspondencias con módulos nativos futuros.

### Conservado
- Wallpaper original `Default.png` sin modificar.
- Estética mate, minimalista, sin mensajes promocionales.
- Shell flotante/mosaico, editor, terminal, explorador y datos de archivos virtuales.

## 0.7 — Escritorio original

Interfaz oscura mate con barra superior e inferior, gestor de ventanas, tres escritorios, editor, terminal, explorador, navegación offline y configuración visual.
