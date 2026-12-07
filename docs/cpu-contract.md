# CPU x86-64, excepciones e interrupciones

## Alcance y contratos

`cpu_initialize()` instala el estado del BSP una sola vez, en Ring 0 y con IF=0.
La entrada MASM ya debe haber preparado pila y x87/SSE2; la UART debe estar lista
para poder emitir un diagnóstico. La interfaz de `lumira/cpu.h` encapsula la
GDT, la TSS, la IDT y el formato de los frames.

La función devuelve `false` ante inicialización repetida o discrepancia al leer
GDTR, IDTR, TR, CS, SS o el tipo busy del descriptor TSS. El core considera ese
fallo fatal: no hay rollback ni reintento sobre estado parcialmente instalado.
No existe finalización; las tablas y pilas pertenecen a la imagen durante toda
la vida del BSP. Esta API C interna se recompila junto con sus consumidores.

`cpu_initialize_secondary` instala y comprueba las tablas de un AP usando
almacenamiento alineado y pilas que el core mantiene residentes. El AP invoca
esta entrada una vez desde su pila y su CR3 definitivos, con IF y DF a cero.
Cada AP tiene su propio RSP0 y su propia IST para `#DF`, NMI y `#MC`, con
guardas en los extremos de cada región. [Arranque SMP](smp-startup.md)

`cpu_run_fault_test()` es terminal y solo se invoca por los comandos exactos de
una imagen de prueba. Rechaza ejecución previa a la inicialización, repetida o
con un selector de prueba desconocido deteniendo la CPU. No es una API de drivers
ni un mecanismo de inyección accesible a aplicaciones.

## Tablas y pilas

La GDT tiene un descriptor nulo, código Ring 0 en `0x08`, datos Ring 0 en `0x10`
y una TSS de 64 bits en `0x18` que ocupa dos entradas. Incluye datos DPL 3
con selector de usuario `0x2b` y código largo DPL 3 con `0x33`. LGDT va seguido de una
transferencia lejana de 64 bits para recargar CS; después se cargan DS, ES, SS y
TR. Los diez bytes de GDTR/IDTR y los 104 de TSS se codifican expresamente en
little endian; no dependen de un `#pragma pack` global.

La TSS apunta inicialmente RSP0 a la pila de arranque de 64 KiB. Tiene tres pilas estáticas de
16 KiB, alineadas a 16: IST1 para `#DF`, IST2 para NMI e IST3 para `#MC`. El offset
del bitmap de I/O queda fuera del límite TSS, de modo que no concede permisos
por bitmap a niveles menos privilegiados. Las pilas estáticas del BSP carecen
de guardas. Estas pilas se reservan para el BSP. El diagnóstico Ring 3
instala temporalmente una pila RSP0 independiente de 16 KiB con guardas.

La IDT contiene 256 interrupt gates presentes con selector `0x08`. Durante
cada intervalo de ejecución Ring 3 en el BSP, solo el gate `0x7f` pasa de DPL 0 a DPL 3.
Retornan con `IRETQ` los vectores de teclado (`0x51`), ratón (`0x5c`),
temporizador local (`0xe0`), IPI de prueba, TLB y despertar (`0xe1`–`0xe3`)
y espurio (`0xff`). El vector `#BP` (`0x03`) también retorna cuando el
controlador registrado acepta la excepción. Los controladores del 8042
se enlazan y se ejecutan en el BSP. Los otros vectores y los breakpoints
sin atender terminan en diagnóstico y halt.
[Interrupciones entre procesadores](interprocessor-interrupts.md) · [Contrato del temporizador](local-timer.md) · [Entrada por IRQ](milestone-26.md)

Los vectores arquitectónicos con código de error no deben usarse para
`INT n` de software ni para enrutar interrupciones de dispositivos.

La tabla constante de direcciones de los stubs pertenece a `.rdata`, con permiso
READ explícito en MASM. El nombre `_CONST` por sí solo no impone solo lectura.
El verificador PE rechaza `.rdata` o `.pdata` escribibles o ejecutables, y los
tests alteran esos permisos para comprobar el rechazo.

La instalación no es atómica: entre LGDT y LIDT existe un intervalo que depende
del entorno inicial del cargador. IF=0 no bloquea NMI ni machine check. No se ha
probado inyección durante esa transición ni tolerancia a NMI anidada. Las tablas
y los gates modificados por hardware/pruebas se acceden como `volatile`; esto
no reemplaza sincronización SMP ni hace concurrente el módulo.

## Frame y ABI Microsoft

En modo de 64 bits, el hardware alinea RSP a 16 antes del frame y guarda SS,
RSP, RFLAGS, CS y RIP, además del código de error en los vectores que lo tienen.
El stub añade un cero para los vectores sin error y después el número de vector.
El layout privado resultante, desde la dirección entregada en RCX, es:

| Offset | Campo de 64 bits |
| --- | --- |
| 0 | Vector |
| 8 | Error real o cero sintético |
| 16 | RIP guardado por hardware |
| 24 | CS |
| 32 | RFLAGS |
| 40 | RSP interrumpido |
| 48 | SS |

El frame normalizado tiene 56 bytes y dirección módulo 16 igual a 8. Los stubs
terminales reservan 40 bytes antes de `CALL`, repartidos entre 32 de shadow
space y 8 de ajuste. Limpian DF y capturan CR2 en RDX. CR2 solo tiene
significado causal para un fallo de página.

El controlador fatal imprime vector, error, RIP, RSP y CR2 en el BSP y
termina en `CLI/HLT`.
El AP se detiene localmente sin usar la UART. Un fallo de UART también
termina sin recuperación.
No hay garantía de diagnóstico completo si la excepción se produce dentro del
propio diagnóstico, si hay anidamiento o si la pila normal está dañada.

MASM genera `.pdata/.xdata`: `.pushframe` describe el frame de hardware y
`.allocstack` las reservas adicionales. Se inspeccionaron 256 entradas de unwind,
246 sin error y 10 con error. `x64_load_tables` describe su reserva de 16 bytes;
el destino posterior al RETF es un rango leaf con el RSP original. Esta metadata
no equivale a implementar SEH, backtraces ni recuperación. La entrada inicial
desde Limine sigue siendo una frontera terminal sin caller Microsoft.

## Breakpoints de kernel

`cpu_bind_breakpoint()` registra una función residente una sola vez desde
el BSP con IF=0, después de instalar sus tablas y antes de liberar los AP.
Devuelve `false` si se incumplen las precondiciones comprobadas. Cada CPU
entrega al callback una vista de solo lectura válida durante la llamada, con
el RIP guardado, el RSP original, RFLAGS y el ID xAPIC. El callback puede
recibir llamadas concurrentes de distintas CPU. Devuelve `true` para
reanudar y debe mantener IF a cero, evitar bloqueos y consumir los datos
antes de retornar.

`INT3` guarda el RIP de la instrucción siguiente y carece de código de error.
El stub conserva los registros volátiles de Microsoft x64 y guarda x87,
XMM y MXCSR mediante `FXSAVE64`. Llama a C con pila alineada, shadow space,
DF limpio y el estado x87/MXCSR inicializado. Los registros no volátiles se
conservan por ABI. Tras la aceptación, `FXRSTOR64` y `IRETQ` restauran el
contexto original. La excepción síncrona no utiliza EOI. Un breakpoint
sin callback, rechazado o recursivo sigue la ruta fatal. La entrega se
limita a Ring 0 y al estado de CPU utilizado por el kernel actual.
[Intel SDM, volumen 3A](https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-3a-part-1-manual.pdf) · [ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention?view=msvc-170)

## Diagnóstico de usuario

En el BSP, `x64_run_user_probe` suspende el caller Microsoft x64, instala
RSP0, habilita temporalmente el gate de diagnóstico y desciende a CPL 3
mediante `IRETQ`. El core proporciona una raíz de usuario activa, un RIP bajo,
una pila de usuario alineada y la pila RSP0 con guardas. `IF` e `IOPL` están a
cero durante el código de prueba. La entrada limpia los registros de usuario
salvo el argumento explícito y conserva el estado del lado kernel.

El despachador confirma los selectores y que el frame normalizado está en
el extremo exacto de RSP0. Registra RIP, RSP, RFLAGS, vector, error y CR2
cuando corresponde. La salida MASM vuelve a la pila suspendida y restaura
el estado no volátil. CPU restaura el gate DPL 0 y el RSP0 anterior antes de
retornar. El diagnóstico trata la excepción como fin de la ejecución de
prueba. El resto de los fallos conserva su ruta terminal.
[Contrato y pruebas Ring 3](milestone-30.md)

La variante planificable inicializa el frame de usuario con IF=1. El
despachador del vector `0xe0` valida CS, SS y la posición del frame en
RSP0 e informa al HAL del origen. Cuando el callback del planificador decide desalojar, guarda
la continuación del IRQ en esa pila mediante `x64_user_swap`. Al
reanudar el hilo, el BSP reinstala CR3, el gate y RSP0. La continuación
retorna por el epílogo del IRQ hasta `IRETQ`. El gate de salida recoge
RAX como código de terminación. La entrada y la suspensión del lado kernel
conservan IF=0.
[Planificación Ring 3](milestone-31.md)

## Verificación de fallos

`BootInfo` pasó al contrato interno v2: el booleano de smoke se sustituyó por
`BootTestMode`. Los comandos solo coinciden con la cadena completa, incluido su
terminador, por ejemplo `smoke`, `smoke-ud2`, `smoke-pf`, `smoke-df` y `smoke-bp`.
Una cadena desconocida deja las pruebas desactivadas. La imagen de ejecución
normal no contiene estos comandos.

- `#UD`: ejecuta `UD2`; comprueba vector 6, error sintético cero y RIP exacto.
- `#PF`: lee la dirección lineal cero, ausente también en las tablas propias;
  comprueba vector 14, error cero, CR2 cero y RIP exacto de la instrucción de carga.
- `#DF`: marca no presente el gate de `#PF` y provoca esa misma lectura. El `#NP`
  durante la entrega de `#PF` escala a doble fallo. Comprueba vector 8, error cero,
  CR2 cero y que todo el frame normalizado esté dentro de la pila IST1.
- `#BP`: ejecuta `INT3` con IF=0 y sin controlador registrado. Comprueba
  vector 3, error cero y RIP exacto de la instrucción posterior.

El hito de memoria virtual añade `smoke-ro`, `smoke-nx` y `smoke-unmap`: inducen
`#PF` con errores 3, 17 y 0 respectivamente. Comprueban CR2 igual a la ventana de
prueba y RIP igual al store, al destino NX o al load previsto. Los tests RO/unmap
precargan la traducción antes de cambiarla para comprobar la invalidación TLB.

Todas comprueban además CS de kernel, IF guardado a cero y alineación del
frame. Solo entonces se imprime `LUMIRA:FAULT:EXPECTED` y se escribe `0x11` al
dispositivo QEMU `isa-debug-exit`, que produce salida 35. Cualquier discrepancia
emite `LUMIRA:FAULT:FATAL` y se detiene sin éxito. La prueba externa exige los
markers de entrada, tablas y boot, el vector esperado y el código de salida.
Un timeout, triple fallo o reset no se acepta como resultado correcto.

## Fuentes arquitectónicas

- [Intel SDM, volumen 3A](https://cdrdv2-public.intel.com/874249/253668-090-sdm-vol-3a.pdf):
  secciones de descriptores, TSS, entrega de excepciones en IA-32e y doble fallo.
- [ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention):
  shadow space, alineación y registros.
- [MASM .PUSHFRAME](https://learn.microsoft.com/en-us/cpp/assembler/masm/dot-pushframe):
  representación del frame de hardware en unwind.
- [Unwind x64](https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64):
  operaciones de unwind y requisitos de prólogos.
- [MASM SEGMENT](https://learn.microsoft.com/en-us/cpp/assembler/masm/segment):
  atributos COFF explícitos y alias del nombre de sección.

PMM y VMM ya utilizan estas tablas de CPU durante el cambio de CR3. La memoria
reclamable del cargador permanece reservada hasta incorporar una política explícita.
