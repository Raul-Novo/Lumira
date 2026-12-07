# Inventario de licencias y procedencia

El `LICENSE` raíz se aplica al código y documentación originales nuevos de
Lúmira. No cambia las licencias por archivo, los avisos existentes ni los derechos
de terceros. No se ha publicado ni enviado este repositorio a un remoto.

| Componente | Versión/procedencia | Licencia y uso |
| --- | --- | --- |
| Código nuevo de Lúmira | Este repositorio | MIT; fuentes kernel, tests, scripts y documentación nueva |
| Limine BOOTX64.EFI | 12.9.6; ZIP oficial fijado en `tools/dependencies.json` | BSD-2-Clause y componentes enumerados en su inventario; incluido en la imagen local |
| `third_party/limine/limine.h` | limine-protocol `6e85ddd6f928b5b512015c4d47d1cfce2fd28079` | 0BSD; aviso completo dentro del archivo; vendorizado sin cambios funcionales |
| OVMF/EDK II | Copias de la instalación local de QEMU, con hashes en `build/firmware/provenance.json` | BSD-2-Clause-Patent y terceros según `edk2-licenses.txt`; firmware de pruebas, fuera de la imagen del OS |
| QEMU | Instalación local 11.1.0 | Herramienta de desarrollo; no se redistribuye desde el repositorio |
| MSVC, LINK, MASM, Intel ICX | Instalaciones del desarrollador | Herramientas externas sujetas a sus licencias; no vendorizadas ni incorporadas como runtime al kernel |
| LLVM, Python, Conda, Git, PowerShell | Instalaciones del desarrollador | Herramientas externas; no se redistribuyen |
| Inter Regular | [Inter 4.1](https://github.com/rsms/inter/releases/tag/v4.1), `extras/ttf/Inter-Regular.ttf` | SIL OFL 1.1, © The Inter Project Authors. TTF original en el repositorio, máscaras derivadas en el kernel, licencia original en la ESP |
| Pillow | [Pillow 12.3.0](https://github.com/python-pillow/Pillow/blob/12.3.0/LICENSE), wheel fijado en `tools/requirements-font.txt` | MIT-CMU. Pillow y FreeType del wheel se usan en el host durante la compilación y pruebas |
| `.clang-format`, `.clang-tidy` | Archivos originales recibidos | SPDX GPL-3.0-or-later conservado; solo configuración de herramientas, no código del kernel |
| `.clangd`, `GUIA_ESTILO_C23.md` | Archivos originales recibidos | No se ha identificado una licencia explícita; conservar procedencia y solicitar revisión antes de distribuirlos |
| `assets/wallpapers/Default.png` | Recurso original del usuario | Derechos de redistribución por confirmar; no se ha relincenciado ni reemplazado |

## Avisos incluidos

- `third_party/limine/LICENSE`: texto completo del cargador.
- `third_party/limine/3RDPARTY.md`: inventario upstream completo, incluidas
  atribuciones y textos de sus componentes, sin reducirlo a la licencia principal.
- `third_party/limine/limine.h`: copyright y texto 0BSD íntegros.
- `assets/fonts/inter/LICENSE.txt` contiene el aviso y la SIL OFL 1.1
  originales de Inter. La imagen lleva el mismo archivo como `FONTOFL.TXT`.
- `LICENSES/GPL-3.0-or-later.txt`: texto de referencia de GPLv3 obtenido del
  repositorio [SPDX license-list-data](https://github.com/spdx/license-list-data).
- Las imágenes llevan `LICENSE.TXT` y `3RDPARTY.TXT` de Limine. Preparar firmware
  copia también `edk2-licenses.txt` de la instalación de QEMU a `build/firmware/`.

Limine incluye componentes 0BSD, MIT, BSD, Apache y otras atribuciones detalladas
en su inventario. Se conserva **todo** el inventario que acompaña al binario,
incluido el material relativo a fuentes bajo licencias alternativas. No se ha
copiado código GPL de un driver de filesystem ni código propietario al kernel.

Las configuraciones GPL preexistentes se conservan como archivos independientes
de tooling. No se afirma que todo el repositorio sea exclusivamente MIT. Cualquier
redistribución de esos archivos debe respetar sus condiciones; no se infiere de
su presencia una relicencia automática del código original independiente.

El 14-11-2026 se modificó la clasificación de nombres en `.clang-tidy` para
estructuras opacas de LLVM 23; conserva GPL-3.0-or-later y sus avisos originales.
Los runtimes ASan/UBSan se usan desde LLVM únicamente para ejecutables locales de
test hospedado. No se incorporan al kernel ni se distribuyen desde el repositorio.

## Revisión antes de distribución pública

Confirmar titularidad/licencia del fondo, guía y configuración sin licencia
explícita; conservar avisos GPL donde correspondan; revisar el conjunto exacto de
firmware si se decide distribuirlo junto al OS. Este inventario registra la
procedencia observada y las cuestiones pendientes, no una opinión jurídica.

El perfil local incluye un BGR derivado del PNG original y conserva sus
condiciones. El objetivo `image` admite `WALLPAPER=0` para excluir el recurso
de la ESP. La preparación usa GDI+ de Windows en el host. El kernel y el ESP
no contienen GDI+. Los artefactos del hito se mantienen en desarrollo local.
La futura selección de una implementación NTFS requiere una revisión propia y
todavía no se ha realizado.
