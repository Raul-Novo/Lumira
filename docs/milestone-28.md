# Hito 28 · Breakpoints de kernel recuperables

El kernel puede volver de un `INT3` en Ring 0, tanto en el BSP como en
los AP. El consumidor se registra durante el arranque y decide sobre
una copia de solo lectura del contexto. La IDT conserva DPL 0. El modo smoke registra su controlador para
confirmar la reanudación de un hilo que ejecuta sobre una pila con guardas.
El arranque normal deja el controlador sin registrar.
[Contrato de CPU](cpu-contract.md)

La entrada MASM añade el vector y un cero sintético para entregar al
despachador el frame normalizado. La CPU deja RIP en la instrucción
posterior a `INT3`. El retorno restaura RFLAGS y RSP desde el frame de
hardware, los registros volátiles guardados por el stub y el estado
x87/SSE2 de `FXSAVE64`. La excepción comparte la rutina de preservación
de estado de las IRQ y usa una salida sin EOI.
[Intel SDM, volumen 3A](https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-3a-part-1-manual.pdf) · [ABI Microsoft x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention?view=msvc-170)

Un breakpoint que el callback no reclama, uno recursivo en la misma CPU
o uno sin controlador pasa al diagnóstico fatal. Esta interfaz aún
carece de registro dinámico, edición del frame, un depurador y soporte
para transiciones desde Ring 3. Los fallos de página siguen siendo terminales.

## Verificación

```powershell
.\tools\Build.ps1 -Target image
.\tools\Run-Qemu.ps1 -Smoke
.\tools\Run-Qemu.ps1 -CpuCount 4 -Smoke
.\tools\Run-Qemu.ps1 -Fault bp
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba positiva exige una entrega por ejecución, el RIP exacto posterior
a `INT3`, el RSP del hilo y los bits IF, DF y CF. Tras `IRETQ` verifica
también RAX, RCX, RDX y R8–R11, muestras de XMM0 y XMM5, MXCSR, la palabra
de control x87 y el valor presente en su pila. El manejador comprueba
IF y DF a cero durante la llamada. El runner exige los marcadores
del BSP y los IDs observados de todos los AP antes de aceptar la salida 33.

La prueba negativa comprueba la ruta fatal del breakpoint sin controlador.
Exige vector 3, error cero, RIP exacto tras la instrucción y salida 35.
La inspección COFF comprobó el opcode `CC`, el retorno `IRETQ` y la
entrada de unwind del frame de hardware.

La matriz completó 65 escenarios de arranque y fallo controlado en QEMU,
incluido el retorno en 32 CPU, y los siete perfiles de interacción del
escritorio. MSVC y clang-cl en Debug y Release e Intel ICX en Release
pasaron la verificación PE32+ sin imports. También pasaron clang-tidy,
clang-format para el C modificado y las pruebas hospedadas con
AddressSanitizer y UndefinedBehaviorSanitizer.
