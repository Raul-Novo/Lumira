# Hito 30 · Primer contexto Ring 3

El [hito 31](milestone-31.md) amplía esta etapa con desalojo por temporizador
y préstamo de mapeos altos durante cada intervalo de ejecución.

El smoke del BSP ejecuta un fragmento MASM en Ring 3 con un CR3 propio.
El fragmento reside en el kernel PE32+ sin imports y se copia a una página
de código de usuario RO/X. La pila de usuario es RW/NX y tiene una página
ausente a cada lado. La ventana baja de prueba queda ausente en el CR3 padre.

La raíz de usuario toma prestadas las entradas altas de supervisor. El VMM
conserva la propiedad de los niveles inferiores del kernel y mantiene los
mapeos del padre fijos hasta que se destruye el hijo. Cada raíz de usuario
posee sus tablas bajas con U/S en los cuatro niveles. El core conserva la
propiedad de las páginas de datos hasta destruir ese árbol.
[Contrato VMM](virtual-memory.md) · [Intel SDM, volumen 3A](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf)

La entrada MASM construye el frame de `IRETQ` con los selectores DPL 3 y
`IF=0` e `IOPL=0`. Guarda los registros no volátiles y la imagen x87/SSE2
del kernel. Inicializa el estado visible desde CPL 3 y limpia FS y GS
durante la prueba. Al entregar una excepción o el `INT 0x7f` de prueba,
la CPU usa una pila RSP0 de 16 KiB con guardas. El despachador valida la
posición exacta del frame y los selectores. La salida vuelve a la pila
suspendida, restaura los registros del caller y devuelve el resultado.
El VMM vuelve a cargar la raíz del kernel antes de liberar las páginas.
[Contrato CPU](cpu-contract.md) · [Intel SDM, volumen 3A](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf) · [ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention?view=msvc-170)

## Casos de QEMU

| Caso | Operación en Ring 3 | Resultado exigido |
| --- | --- | --- |
| 1 | Guardar CS en la pila de usuario y ejecutar `INT 0x7f` | CS `0x33`, retorno por pila RSP0 y RIP posterior al INT |
| 2 | Leer una dirección de supervisor | `#PF` con error 5 |
| 3 | Escribir en la página de código de usuario | `#PF` con error 7 |
| 4 | Ejecutar desde la pila NX | `#PF` con error 21 |
| 5 | Leer bajo la pila en su guarda ausente | `#PF` con error 4 |
| 6 | Ejecutar `OUT` con IOPL 0 y sin permiso de I/O en TSS | `#GP` con error 0 |

Cada caso comprueba también RIP, RSP y RFLAGS. Los fallos de página
validan CR2. Al final, la prueba compara la contabilidad del PMM y la de
la raíz del kernel antes y después de reclamar la pila RSP0, los datos y
las tablas privadas. La suite hospedada crea dos raíces para la misma
dirección virtual, comprueba los PTE de cada nivel y valida los límites
de activación, mutación y reclamación. La inspección COFF confirma `IRETQ`,
la metadata de unwind de la entrada y una sección fuente de solo lectura
para el fragmento copiado, sin relocations en sus instrucciones.

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke
.\tools\Run-Qemu.ps1 -CpuCount 4 -Smoke
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La ejecución se limita al código acotado del smoke y funciona con IRQ
enmascarables deshabilitadas. El gate de prueba queda en DPL 0 fuera de esa
llamada. La etapa de procesos, hilos de usuario planificables, carga de
aplicaciones PE, syscalls y ejecución en los anillos 1 y 2 continúa pendiente.

La matriz completó 65 escenarios de arranque y fallo en QEMU. Los 19 smoke
positivos verificaron los seis casos Ring 3 cada uno, con hasta 32 CPU.
Pasaron los siete perfiles gráficos, los cinco PE32+ sin imports, el
análisis estático y las suites hospedadas con ASan y UBSan.
