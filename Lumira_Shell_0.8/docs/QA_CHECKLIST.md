# Validación manual y automática · Lúmira Shell 0.8

## Automatización disponible

Ejecutar desde el directorio extraído:

```powershell
node --check .\app.js
node --check .\drag-math.js
node --test .\tests\drag-math.test.js
```

### Pruebas de regresión de ventana

- [ ] Arrastrar una ventana desde un punto de la barra de título **que no sea su esquina**. El cursor debe conservar la misma distancia respecto a esa esquina durante todo el arrastre.
- [ ] Mover 120 px a la derecha y 70 px hacia abajo. La ventana debe trasladarse aproximadamente esa cantidad, sin salto inicial.
- [ ] Arrastrar cerca del borde superior: aparece guía de snap y se maximiza al soltar.
- [ ] Ajustar la ventana a izquierda y derecha.
- [ ] Redimensionar por la esquina inferior derecha sin saltos y sin cambiar la posición de la esquina superior izquierda.
- [ ] Desactivar el mosaico y volver a mover ventanas.

## Cuentas y sesión

- [ ] Abrir avatar superior → cambiar usuario y seleccionar Invitado.
- [ ] Comprobar que cambia el avatar y la ruta inicial de la terminal/explorador.
- [ ] Crear una cuenta nueva desde Usuarios y comprobar que aparece en el selector.
- [ ] Bloquear pantalla y volver a entrar sin contraseña (solo demo).
- [ ] Eliminar una cuenta no activa; la activa no debe poder eliminarse desde este panel.

## Paneles

- [ ] Activar/desactivar Wi-Fi desde Configuración y comprobar que se refleja en Redes y Centro de control.
- [ ] Cambiar el volumen desde Configuración → Sonido; debe reflejarse en Centro de control.
- [ ] Iniciar/detener servicios no críticos; los críticos deben estar protegidos.
- [ ] Habilitar/deshabilitar un dispositivo.
- [ ] Instalar/desinstalar entradas del catálogo de paquetes simulado.
- [ ] Comprobar y aplicar actualización de ejemplo; consultar historial.
- [ ] Ver las operaciones anteriores en Eventos, filtrar y exportar JSON.
- [ ] Cambiar tema, color de acento y fondo; conservar el original en galería.
- [ ] Recorrer todas las pestañas de Configuración.
- [ ] Restaurar datos de demostración y confirmar que se reinicializan perfiles y preferencias.

## Interoperabilidad entre apps

- [ ] Crear carpeta con `mkdir` en Terminal; verla en Explorador.
- [ ] Crear archivo con `touch`, editarlo y guardarlo con `Ctrl+S`.
- [ ] Abrir Procesos; cerrar una ventana y comprobar que desaparece del gestor.
- [ ] Cambiar entre espacios virtuales manteniendo ventanas separadas.

## Límites del prototipo

No afirmar que se han probado GPU real, Windows NT, NTFS, red real, autenticación, cifrado ni gestión de discos. El navegador puede variar el comportamiento de atajos y almacenamiento local.
