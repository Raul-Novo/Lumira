# Lúmira Shell → arquitectura nativa

## Regla fundamental

La maqueta 0.8 establece **estados, flujos y expectativas de interfaz**, no implementa servicios nativos. El código de HTML/JS no debe trasladarse literalmente al kernel. La futura GUI debe comunicarse con interfaces públicas verificables y mantener separación entre front-end y servicios.

## Black boxes por servicio

| Servicio | Operaciones públicas deseadas | Errores y estados |
|---|---|---|
| `SessionService` | `enumerate_users`, `login`, `lock`, `switch`, `logout` | Usuario inexistente, autenticación fallida, sesión bloqueada |
| `UserService` | `create_user`, `set_role`, `delete_user`, `enumerate_groups` | Acceso denegado, SID existente, usuario en uso |
| `SettingsService` | `get`, `set`, `subscribe`, `reset` | Valor inválido, política administrada, almacenamiento no disponible |
| `WindowManager` | `create`, `focus`, `move`, `resize`, `minimise`, `tile`, `switch_workspace` | Handle inválido, coordenadas no admitidas, sesión inactiva |
| `DisplayService` | `enumerate_displays`, `set_mode`, `set_scale`, `set_hdr` | Modo incompatible, dispositivo no disponible, permisos insuficientes |
| `NetworkService` | `enumerate_interfaces`, `configure`, `connect`, `diagnose` | Sin enlace, autenticación de red, timeout |
| `DeviceService` | `enumerate`, `enable`, `disable`, `inspect_driver` | Dependencias activas, acceso denegado, driver fallido |
| `ServiceManager` | `enumerate`, `start`, `stop`, `restart`, `inspect_dependencies` | Dependencia ausente, servicio protegido, timeout |
| `PackageManager` | `search`, `install`, `update`, `remove`, `verify_signature` | Firma inválida, dependencia, rollback necesario |
| `SecurityMonitor` | `access_check`, `query_token`, `audit_event` | Derecho no concedido, objeto no válido |
| `EventLog` | `write`, `query`, `filter`, `export` | Retención, sin espacio, acceso denegado |
| `UpdateService` | `check`, `download`, `stage`, `apply`, `rollback` | Firma, espacio, dependencia, recuperación fallida |
| `FileService` | `open`, `read`, `write`, `enumerate`, `rename`, `delete` | Path inválido, ACL, compartición, I/O defectuosa |

Los nombres son conceptuales; no se impone sintaxis C++ al kernel C23. Para el kernel se recomiendan contratos C/handles opacos, ABIs estables y estructuras versionadas.

## Arrastre de ventanas

**Precondiciones:** ventana en modo flotante, puntero primario, barra de título activa, ventana no maximizada.

**Entrada:** rectángulo original en coordenadas lógicas del desktop, posición inicial del puntero en el mismo espacio y posición actual.

**Salida:** nuevo rectángulo limitado por la política de visibilidad; se conserva el offset relativo del punto de agarre.

**Fallos:** cancelación de la captura, ventana cerrada, cambio de escritorio, escalado de pantalla, rotación o desconexión de monitor.

**Detalles de implementación:** no almacenar puntero y ventana en las mismas propiedades sin nombres diferenciados; usar PointerCapture o su equivalente nativo; evitar transformaciones visuales independientes durante drag; redimensionar mediante el mismo contrato.

## Modelo de licencias

El código original de la maqueta está bajo MIT. El wallpaper del usuario se distribuye por autorización para esta demostración, **sin asumir que es MIT**. Componentes de terceros requieren inventario y avisos legales independientes cuando corresponda.
