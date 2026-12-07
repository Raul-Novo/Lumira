# Catálogo de pantallas de Lúmira Shell 0.8

Documento de referencia para la implementación nativa. Cada pantalla identifica el servicio lógico que necesitará en Lúmira y el alcance de la **maqueta**, no del sistema terminado.

| Pantalla / superficie | Interacciones en la maqueta | Dependencia futura |
|---|---|---|
| Inicio y búsqueda | Buscar/abrir apps | App Registry, Search Service |
| Barra de tareas | Enfoque, minimizar/restaurar | Shell Service, Window Manager |
| Barra superior | Escritorios, reloj, usuario, controles | Session Manager, Time Service |
| Menú contextual | Nueva carpeta, fondo, mosaico | File Manager, Settings Service |
| Vista de tareas | Ver y seleccionar ventanas | Window Manager, Compositor |
| Centro de control | Conectividad, brillo, audio, concentración | Network, Display, Audio, Power |
| Calendario y notificaciones | Navegar meses, seleccionar día, limpiar avisos | Time, Notifications |
| Bloqueo y selección de sesión | Seleccionar perfil, entrar | Login, Authentication, Session Manager |
| Usuarios | Crear perfiles, eliminar, cambiar | Identity, SID, Token, Profile Manager |
| Explorador | Rutas, búsqueda, copiar, renombrar y borrar | Object Manager, VFS, NTFS, Mount Manager |
| Editor | Abrir/guardar texto | File I/O, Text Service |
| Terminal | Comandos sobre FS simulado | Console, Shell, Process, VFS |
| Procesos | Métricas ilustrativas, cerrar apps de la maqueta | Process Manager, Scheduler, Telemetry |
| Discos | Volúmenes NTFS ficticios | Storage Stack, Partition Manager, VFS |
| Imágenes | Fondo predeterminado | Image Codec, Asset Service |
| Navegador documental | Páginas `lumira://` | Web Engine or Documentation Service |
| Configuración | Prefs visuales, UI, usuario, red, idioma, privacidad, energía, actualizaciones | Settings API y servicios especializados |
| Redes | Conexiones simuladas y diagnóstico | TCP/IP Stack, Network Manager, Winsock |
| Dispositivos | Árbol por categorías y estados simulados | PnP Manager, HAL, Driver Manager |
| Servicios | Inicio/detención estados de servicios ficticios | Service Control Manager, Security |
| Aplicaciones | Catálogo de paquetes de ejemplo | LPM, Package Database, Dependency Resolver |
| Seguridad | Firewall y permisos simulados, visor de auditoría | Security Monitor, ACL, Tokens, Firewall |
| Actualizaciones | Comprobar, aplicar y revisar actualización ilustrativa | Update Service, Verified Boot, Rollback |
| Eventos | Filtrado y exportación JSON | Event Log, Telemetry, Audit |
| Sistema | Objetivos de arquitectura | Hardware Inventory, Version Service |

## Configuración: mapa de categorías

- Apariencia: tema, fondo original y personalización de acento.
- Escritorio: mosaico, iconos, densidad y atajos.
- Pantallas: esquema conceptual 4K + 1080p, escalado, frecuencia y objetivos HDR/VRR.
- Accesibilidad: movimiento reducido y navegación por teclado.
- Cuentas: sesión activa y política de bloqueo.
- Redes: adaptadores y selección DNS simulada.
- Dispositivos: acceso al administrador PnP.
- Sonido: ruta de audio y deslizador de volumen.
- Energía: perfiles y suspensión conceptual.
- Privacidad: cámara, micrófono, ubicación, notificaciones y protección.
- Aplicaciones: gestor de paquetes y servicios.
- Actualizaciones: revisión e historial conceptual.
- Idioma y hora: idioma regional y zona horaria de ejemplo.
- Sistema: versión y restauración de datos de la maqueta.

## Próximas superficies nativas que esta maqueta aún no implementa

Son candidatas para futuras referencias visuales, no funciones actuales: asistente de instalación UEFI, particionado con protección de datos, recuperación del sistema, asistente de accesibilidad inicial, búsqueda e indexación del contenido, editor de registro, administrador de políticas, configuración de cuentas con credenciales reales, gestión de permisos NTFS avanzada, perfiles multimonitor reales, impresión, rutas de audio por dispositivo, VPN, firewall de reglas, administración remota y gestor de certificados.
