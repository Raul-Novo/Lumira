# Lúmira

Lúmira es un sistema operativo de escritorio independiente, actualmente en desarrollo. Su objetivo es ofrecer un kernel híbrido inspirado en Windows NT, una arquitectura modular y un entorno gráfico propio.

El kernel está escrito en C23 y ensamblador MASM para x86-64, utilizando el formato PE32+ y la ABI Microsoft x64.

## Estado actual

- Arranque UEFI mediante Limine, verificado en QEMU.
- Gestión de memoria física y virtual, heap y protección de páginas.
- Soporte multiprocesador (SMP), interrupciones y temporizadores.
- Planificación de hilos con desalojo y ejecución de procesos en Ring 3.
- Cargador PE32+, llamadas al sistema, handles, eventos e IPC.
- Servicios nativos de usuario y supervisión de procesos.
- Escritorio gráfico propio con gestión de ventanas, espacios de trabajo, búsqueda, accesibilidad y escalado DPI.
- Pruebas automatizadas del kernel y del escritorio.

## Compilación

Requiere Windows x64, Visual Studio C++ Build Tools (MSVC, MASM y NMAKE), PowerShell 7, LLVM, Git, Python 3.13 con Pillow y QEMU con firmware UEFI (OVMF).

Una vez configurado el entorno de desarrollo, desde la raíz del repositorio:

```powershell
nmake /F Makefile
nmake /F Makefile test
nmake /F Makefile run
```

Consulta la [guía de desarrollo](docs/development.md) para configurar las dependencias.

## Próximos objetivos

- Ampliar la gestión de procesos, servicios y controladores.
- Implementar el I/O Manager, NTFS y la red.
- Completar el escritorio y añadir aceleración gráfica.
- Avanzar hacia la compatibilidad con Win32.

## Documentación

- [Arquitectura](docs/architecture.md)
- [Entorno de desarrollo](docs/development.md)
- [Entorno gráfico](docs/native-shell.md)

## Licencia

El código original nuevo se distribuye bajo la licencia [MIT](LICENSE). Los componentes de terceros y los archivos preexistentes conservan sus propias condiciones; consulta [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Avisos

No todo el código fue escrito a mano, se utilizó ayuda de inteligencia artificial. Pero la mayoría de código fue escrito a mano. La mayoría de la documentación sí fue escrita por IA.
