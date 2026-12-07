# Hito 33 · Carga de un PE32+ de usuario

El smoke de QEMU ejecuta `native-probe.exe`, enlazado por separado con
MSVC LINK y empaquetado como módulo Limine. El programa comprueba el
argumento de arranque, lee constantes y datos inicializados, y verifica y
escribe 8 KiB de datos que deben empezar a cero. Devuelve el código
`0x5045363455534552` al kernel. La imagen gráfica de arranque sigue su
ruta habitual.

## Contrato de formato

`kernel/loader/pe64.c` decodifica cabeceras y secciones con límites
explícitos. El kernel residente y el cargador de archivos aplican sus
propias reglas de mapeo. El cargador de usuario admite ejecutables x86-64
PE32+ del subsistema Native, con base fija alineada a 64 KiB en el
espacio de usuario. El archivo y la imagen se limitan a 16 MiB, la tabla
a 32 secciones y las cabeceras a una página. Los rangos crudos siguen
el orden de las secciones, con solapamientos rechazados. La sección que
contiene la entrada debe ser ejecutable y la entrada debe estar en sus
bytes inicializados. Los únicos directorios admitidos son los de
excepciones y depuración, como metadatos pasivos dentro de secciones de
solo lectura respaldadas por el archivo.
[Especificación PE/COFF de Microsoft](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format)

La cabecera se mapea como RO/NX. Las secciones se mapean como RX,
RO/NX o RW/NX. Se copian los bytes inicializados que caben en el
tamaño virtual, se descarta el relleno de alineación del archivo y
se rellena el resto de cada página con ceros. La pila RW/NX
compromete toda la reserva declarada, entre 4 KiB y 1 MiB, con una
página sin mapear a cada lado. El binario de diagnóstico usa base
`0x140000000` y pila de 64 KiB.

## Propiedad y ejecución

El core valida que el módulo Limine está contenido en un rango
reservado de ejecutable y módulos y fuera de la imagen del kernel.
Publica un alias de supervisor de solo lectura antes de retirar el
acceso a las respuestas del cargador. El empaquetador protege el
módulo con el hash BLAKE2b que verifica Limine.

`user_image_load` toma prestado el archivo mientras lee y copia sus
datos. El handle opaco posee las páginas privadas, la raíz VMM y la
pila de usuario. El BSP llama con IF=0. Una imagen inválida se
rechaza antes de asignar páginas. Si se agota la memoria a mitad de
la carga, se destruye la raíz inactiva y se devuelven las páginas
registradas. Si falla una invariante de la reclamación, la API
devuelve `USER_IMAGE_CORRUPT` y el caller trata el fallo como fatal.
`user_image_unload` rechaza una raíz activa con `USER_IMAGE_BUSY`.

El core toma prestada la raíz para `scheduler_run_user` y aporta una
pila de transición del kernel con guardas. MASM recibe RSP alineado a
16 bytes y el argumento en RCX, reserva 32 bytes de shadow space y
llama a la función C con el ABI Microsoft x64. La aplicación sale
por `INT 0x7f` con el resultado en RAX. Después se recoge el hilo,
se libera la pila de transición, se descarga la imagen y se retira
el alias del archivo. Las páginas originales del módulo permanecen
reservadas por la política de memoria de arranque.
[Contrato del planificador](milestone-31.md)

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -CpuCount 4 -Smoke
llvm-readobj --file-headers --sections --coff-imports build/bin/msvc/Debug/native-probe.exe
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba del parser comprueba un layout válido, las variantes con
datos sin inicializar, todos los prefijos truncados y casos malformados
como imports, TLS, relocaciones, rangos solapados, entrada en relleno
y páginas W+X. La prueba GPT/FAT32 relee el archivo y el hash de la
configuración. El smoke exige `USER:PE:EXIT=0x5045363455534552` y
`USER:PE:RECLAIMED:OK` antes de `VMM:READY`. Comprueba las guardas,
el permiso del punto de entrada, la ausencia de las direcciones de
usuario en el CR3 del kernel y las cuentas de PMM, VMM y heap antes y
después de ejecutar el archivo.

La matriz verificó 19 ejecuciones del PE en Ring 3, una de ellas con
32 CPU en la VM, y 46 arranques de fallo. Pasaron los siete perfiles
gráficos, clang-format, clang-tidy y las suites con ASan y UBSan.
`llvm-readobj` confirmó PE32+ AMD64, base fija y ausencia de imports y
relocaciones en las cinco variantes del ejecutable de diagnóstico.

El [hito 35](milestone-35.md) incorpora un gestor de procesos en el BSP sobre
este cargador. Quedan pendientes las syscalls públicas, las importaciones,
el enlace dinámico y la ejecución de usuario en los AP.
