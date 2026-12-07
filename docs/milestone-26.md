# Hito 26 · Teclado y ratón por I/O APIC

El escritorio recibe teclado y ratón PS/2 a través del I/O APIC. El
BSP valida MADT antes de retirar Limine. El parser conserva las
direcciones de los controladores y aplica los overrides ISA de GSI,
polaridad y disparo. Valida el checksum, las longitudes, los campos
reservados y las entradas duplicadas. El HAL lee el alcance de cada
controlador del registro de versión, comprueba que las ventanas GSI
sean disjuntas y registra sus mapeos UC. La ventana empieza en
`0xffffc70000000000`. `kernel/core/address_windows.h` reúne las bases
fijas, incluida la reserva separada para la prueba de remapeo SMP.
[ACPI 6.6, §5.2.12](https://uefi.org/specs/ACPI/6.6/05_ACPI_Software_Programming_Model.html)

## Entrega y propiedad

El BSP enmascara las entradas al asumir el I/O APIC. Para PS/2 instala
dos vectores MASM con la misma salvaguarda de contexto que el
temporizador y verifica la ruta física de cada GSI antes de habilitar
su entrada. La CPU que atiende la IRQ consume como máximo un byte y
emite EOI en su APIC local. El estado auxiliar del 8042 identifica
qué puerto posee el byte. En ese punto el core puede señalar al
planificador, con IF todavía enmascarado. [Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)

El driver publica eventos completos en una FIFO de 128 posiciones.
El productor y el consumidor son del BSP y acceden con IF=0. Si se
llena la cola se descartan los eventos pendientes y se entrega
`INPUT_RESET` seguido del evento nuevo, conservando la posición del
decodificador. El evento compartido del planificador fusiona señales.
La FIFO conserva el orden de los eventos disponibles.

El bucle gráfico drena hasta 64 eventos por iteración. Presenta con
las IRQ habilitadas y espera un evento cuando queda en reposo. Si
sigue una animación, añade un plazo HPET de 10 ms a la espera. Una
superficie que abre con opacidad cero no ensucia su rectángulo hasta
el primer fotograma visible. El escritorio mantiene el sondeo como
ruta de reserva si existe el 8042 y no se puede armar su ruta de IRQ.
La rama gráfica automatizada exige que la ruta por I/O APIC esté
activa. El destino actual es el BSP. USB HID, PCI/MSI, migración de
IRQ y hardware físico siguen pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -CpuCount 4 -Capture -Resolution 1600x900
.\tools\Run-Qemu.ps1 -CpuCount 1 -Capture -Resolution 1600x900 -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada de MADT usa dos controladores y un override de
ratón activo en nivel bajo. Comprueba las rutas por defecto y rechaza
longitudes inválidas, polaridad reservada, direcciones duplicadas y
checksum incorrecto. QMP deja que el invitado se bloquee en la espera y
envía teclas. Exige un despertar del planificador y la apertura de
Inicio. Después exige eventos de ratón, arrastre y cierre visibles,
con comprobación de píxeles. Se verifican los perfiles gráficos con
animaciones y con movimiento reducido.

La matriz pasó 60 casos de arranque y fallo controlado, cuatro perfiles
QMP con entrada por I/O APIC, cinco verificaciones PE32+ sin imports,
clang-tidy y las suites hospedadas con ASan y UBSan.
