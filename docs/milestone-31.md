# Hito 31 · Hilo de usuario planificable

Un hilo ordinario del BSP puede ejecutar un contexto en Ring 3 mediante
`scheduler_run_user`. El caller toma a su cargo la raíz privada y las
páginas de código, pila y transición. El Executive conserva la llamada
hasta que el código de usuario termine por el gate de salida o por una
excepción. `INT 0x7f` devuelve el código de RAX. Un fallo devuelve vector,
error, RIP y CR2 cuando corresponde.

## Desalojo y reanudación

1. El VMM selecciona la raíz privada y CPU instala la pila de transición
   con guardas en RSP0. La entrada MASM prepara el contexto de Ring 3 con IF=1.
2. El temporizador interrumpe el código de usuario y el HAL emite EOI.
   Si hay otro hilo listo, el planificador suspende la continuación
   del IRQ en la pila RSP0 y vuelve a la pila del hilo en Ring 0.
3. El VMM restaura el CR3 del kernel. La cola FIFO puede despachar el
   siguiente hilo. Cuando selecciona de nuevo al hilo de usuario, el VMM
   instala su raíz y CPU repone el gate y la pila RSP0.
4. La continuación retorna al stub de IRQ. `FXRSTOR64`, las restauraciones
   de registros e `IRETQ` recuperan el contexto de usuario en la instrucción
   interrumpida.

El BSP mantiene IF=0 durante los cambios de espacio y de pila del kernel.
Se preservan los registros no volátiles del ABI y el estado x87/SSE2.
La pila de IRQ contiene los volátiles y el frame de hardware. El gate de
salida queda en DPL 0 durante el intervalo en que corre otro hilo del kernel.
[Intel SDM, volumen 3A](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf) · [Contrato CPU](cpu-contract.md)

El VMM toma prestadas las entradas altas únicamente mientras el hijo está
activo. Las elimina después de restaurar el CR3 del kernel. El padre puede
cambiar sus mapeos cuando el hijo está suspendido. Se vuelven a copiar
las entradas altas vigentes al reanudar.
[Contrato VMM](virtual-memory.md) · [Planificador](cooperative-scheduler.md)

## Verificación

El código de usuario inicializa registros, deja DF activo y espera a que
el hilo de arranque cambie una palabra compartida. Solo el desalojo real
por temporizador permite que el kernel alcance esa escritura. Mientras
el hijo está suspendido, el kernel también asigna y libera una página en
la arena. El hilo de usuario reanuda y verifica IF/DF, RSP, R10, R12,
XMM0, XMM15, MXCSR y el valor x87 antes de salir con código `0x6c`. En una
segunda entrada, provoca un fallo de guarda y el caller recibe el
resultado sin detener el sistema.

La suite hospedada verifica que el árbol hijo elimina las entradas
prestadas tras cada ejecución y que una entrada posterior observa los
mapeos altos actuales. La prueba de desalojo de hilos Ring 0 comprueba
el incremento de su contador desde el valor al arrancar la prueba.
La inspección COFF confirma los prólogos y metadatos de unwind de la
entrada y el cambio de pila, además de `IRETQ` y el gate del fragmento.

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke
.\tools\Run-Qemu.ps1 -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

En este hito, la ejecución se verificó con el fragmento MASM del smoke en el BSP.
El [hito 33](milestone-33.md) usa el mismo contrato para ejecutar un PE32+
independiente. Quedan pendientes los objetos de proceso, las syscalls públicas
y la ejecución de hilos de usuario en los AP.

La matriz completó 65 escenarios de arranque y fallo. Cada uno de los
19 smoke positivos registró un desalojo de Ring 3, reanudación, salida
validada y reclamación, incluso en la VM de 32 CPU. Pasaron siete perfiles
gráficos, cinco verificaciones PE32+ sin imports y las suites con
clang-tidy, clang-format, ASan y UBSan.
