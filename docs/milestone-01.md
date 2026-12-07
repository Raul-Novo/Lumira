# Hito 1 — Kernel PE32+ arrancable

Fecha de verificación: **12 de noviembre de 2026**, entorno Windows x64 del proyecto.

## Resultado

El kernel de C y MASM fue compilado con NMAKE, cargado como PE32+ por Limine bajo
UEFI y ejecutado en QEMU. El punto de entrada invocó código C con ABI Microsoft
x64, validó las respuestas y emitió diagnósticos por COM1. La automatización exigió
`LUMIRA:ENTRY:PE32+:MSX64`, `LUMIRA:BOOT:OK` y salida QEMU **33**.

| Variante | Compilación/enlace | Tests C e imagen | QEMU TCG/Q35 |
| --- | --- | --- | --- |
| MSVC Debug | PASS, `/W4 /WX`, sin imports | PASS | PASS, 256 MiB |
| MSVC Release | PASS, `/O2`, sin imports | PASS | PASS, 128/256/512 MiB |
| clang-cl Debug | PASS, C23 | PASS | PASS, 256 MiB |
| clang-cl Release | PASS, C23 `/O2` | PASS | PASS, 256 MiB |
| Intel ICX Release | PASS, C23 `/O2`, listado Intel explícito | PASS | PASS, 256 MiB |

`clang-format` y `clang-tidy` pasan para el código propio. Los mensajes de
clang-tidy sobre diagnósticos en headers externos no se presentan como hallazgos
del proyecto. La compilación limpia MSVC Debug se comprobó después de `clean`.

Ejemplo del log MSVC Debug:

```text
LUMIRA:ENTRY:PE32+:MSX64
MEMORY:USABLE=0x000000000cd04000
MEMORY:ENTRIES=0x0000000000000022
KERNEL:VIRTUAL=0xffffffff80000000
FRAMEBUFFER:WIDTH=0x0000000000000400
FRAMEBUFFER:HEIGHT=0x0000000000000300
FRAMEBUFFER:PITCH=0x0000000000001000
FRAMEBUFFER:BPP=0x0000000000000020
LUMIRA:BOOT:OK
```

El mapa usable puede variar entre ejecuciones. Los logs completos y los informes
PE permanecen en `build/logs/<toolchain>/<config>` y `build/reports/`.

## Archivos y comandos

Implementación: `kernel/arch/x86_64/entry.asm`, `kernel/boot/`, `kernel/core/main.c`,
`kernel/hal/x86_64/`, `kernel/runtime/memory.asm` y `include/lumira/`.
Construcción y pruebas: `Makefile`, `tools/`, `tests/`, `.gitignore`, modificación
de la ruta de compilation database en `.clangd`.
Recursos y dependencias: `assets/resources.json`, `third_party/limine/`, `LICENSE`,
`LICENSES/`, `THIRD_PARTY_NOTICES.md`. Documentación: `README.md` y `docs/`.

Comandos principales realmente ejecutados:

```powershell
nmake /F Makefile all
nmake /F Makefile test
nmake /F Makefile analyze
.\tools\Build.ps1 -Target clean -Configuration Debug
.\tools\Build.ps1 -Target test -Configuration Debug
.\tools\Build.ps1 -Target test -Configuration Release
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Debug
.\tools\Build.ps1 -Target test -Toolchain clang -Configuration Release
Enable-Intel
.\tools\Build.ps1 -Target test -Toolchain intel -Configuration Release
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 128 -Smoke
.\tools\Run-Qemu.ps1 -Variant msvc/Release -MemoryMiB 512 -Smoke
```

Los comandos se invocaron con `/nologo` o `pwsh -NoProfile -File` donde correspondía.
Todos los scripts Python se ejecutaron mediante Conda `osdev`. Los cuatro tests
Python verifican GPT primaria/secundaria, ambas FAT, cadenas de archivo, LFN,
contenido binario, corrupciones PE y rechazo de destinos fuera de `build/`.
Los tests C cubren errores de boot y límites de las rutinas de memoria.

## Incidencias resueltas y límites

Se mantuvo PE32+ y MSVC. La inspección del cargador fijado confirmó soporte PE64;
la prueba de integración demostró que la imagen producida se ejecuta.
Se corrigieron rutas QEMU con `ArgumentList`, alias NTFS Unicode y snapshot para
IDE; se separaron símbolos de la CRT en tests MASM; se corrigieron dependencias
de includes y diagnósticos del análisis sin silenciar reglas del código propio.

El fondo original conserva SHA-256
`a4fe7f325e23017b574bf140514d205cb50467ab05b1b8b0c2f4ed9532cf9a6d`.
La guía y configuraciones originales se conservaron, junto con sus avisos legales.

El kernel aún depende del estado de arranque de Limine, ejecuta solo el BSP en
Ring 0, usa direcciones fijas, no tiene asignador ni maneja excepciones. No hay
NTFS, GUI, red, Win32, aislamiento de drivers ni soporte físico probado.
No se ejecutaron fuzzing sostenido, ASan/UBSan ni pruebas ARM64.

La próxima tarea técnica es instalar GDT/TSS/IDT y probar una excepción intencional
con diagnóstico determinista, antes de desarrollar la memoria física.

## Control de versiones

- `84c7410`: conservación de los archivos iniciales; el directorio no tenía Git.
- `81afa1e`: implementación funcional de boot, infraestructura y pruebas.
- El registro de este hito y el inventario legal se incorporan en un commit
  posterior de documentación y mantenimiento. No se ha hecho push.
