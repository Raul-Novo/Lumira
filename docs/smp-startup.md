# Arranque de procesadores secundarios

Lúmira solicita la característica MP de Limine y comprueba la topología antes
de publicar las entradas de los AP. El perfil de arranque admite hasta 32 CPU
con xAPIC. La respuesta incluye al BSP y conserva el orden del cargador.
El adaptador comprueba el límite de entradas, el índice del BSP, la unicidad
de los identificadores APIC y que las entradas de lanzamiento estén vacías.
El core recibe solo los valores copiados. El BSP compara su ID de hardware
con el que figura en esa copia.
[Protocolo MP de Limine, revisión fijada](https://github.com/Limine-Bootloader/limine-protocol/blob/6e85ddd6f928b5b512015c4d47d1cfce2fd28079/PROTOCOL.md#mp-multiprocessor-feature)

## Preparación y transferencia

1. El BSP construye la raíz de páginas del kernel y crea la arena en esa raíz
   aún inactiva. El HHDM del cargador permite al asignador inicializar el backing.
   El BSP reserva para cada AP una pila de 64 KiB, tres IST de 16 KiB y una
   región para sus tablas. Comprueba guardas ausentes y permisos RW/NX. Si
   falla una reserva, libera las regiones adquiridas antes de publicar entradas.
2. El adaptador coloca la dirección del registro propio en `extra_argument` y
   publica `goto_address` mediante `XCHG` atómico sobre memoria alineada. Toda
   la topología y las reservas se validan antes de la primera publicación.
   A partir de ese punto, las regiones permanecen reservadas.
3. La entrada MASM recibe el puntero de Limine en RDI. Lee el argumento una
   vez, prepara x87/SSE y llama a C con el ABI Microsoft x64 en la pila del
   cargador. El AP comprueba por sí mismo su ID xAPIC, el estado de paginación
   y el valor de PAT. El cambio de CR3 y RSP se hace en MASM sin acceder a la
   pila anterior tras cambiar la raíz. El código de esa transición está
   presente en los dos espacios virtuales. Las entradas AP son terminales y
   delimitan la ruta de unwind.
4. En la pila propia el AP verifica el CR3 y la dirección de una variable
   local, instala GDT, IDT y TSS y comprueba su lectura desde la CPU. La TSS
   contiene la pila propia de Ring 0 y sus tres IST. El AP configura su xAPIC,
   publica el resultado y entra en un bucle de espera de IPIs. El BSP espera
   la publicación con un plazo de HPET de tres segundos para toda la espera.
   Después intercambia dos IPIs de ida y vuelta con cada AP.
   [Interrupciones entre procesadores](interprocessor-interrupts.md)

## Coordinación

El canal de arranque se compone de valores de entrada inmutables y resultados
escritos por un único AP. Un `XCHG` bloqueado publica el estado después de los
resultados. Una carga alineada de memoria WB con orden acquire en x86-64
permite al BSP consumirlos. Las llamadas MASM restringen el reordenamiento
del compilador. Un fallo de identidad, paginación, pila, tablas, reloj o
plazo produce un estado de error y detiene el arranque del BSP. Las regiones
de un AP ya publicado permanecen residentes incluso si el arranque falla.

El BSP retira sus propias vistas de Limine antes de cambiar CR3. La memoria
física del cargador permanece reservada mientras un AP pueda estar leyendo
su registro o usando su pila provisional. El AP deja de usar ambos al adoptar
la raíz del kernel. Limine sincroniza los MTRR. El kernel exige el mismo PAT
y comprueba las capacidades de paginación en cada AP.

Los AP usan la misma raíz CR3 y mapeos permanentes para su código, pila de
reposo, tablas y APIC. Mientras drenan su cola cooperativa, ejecutan hilos de
kernel en pilas asignadas por el BSP. El BSP adquiere y devuelve los recursos
de esos hilos tras sincronizarse con el AP. Los cambios al VMM, PMM, arena y
heap y la UART siguen siendo responsabilidad del BSP. Cada CPU lee HPET
con su propio historial para resolver sus plazos.
El handler de temporizador usa el APIC y el estado de la CPU interrumpida.
Una excepción de un AP se detiene localmente y deja la UART al BSP.
Tras verificar la topología y los viajes de ida y vuelta, el BSP registra la
invalidación TLB y dirige órdenes a todos los AP en la raíz. La confirmación
se publica dentro del handler, tras `INVLPG`. [Interrupciones entre procesadores](interprocessor-interrupts.md#invalidación-tlb)

Cada AP puede ejecutar un lote asíncrono mientras el BSP trabaja y envía
otros lotes. Cada AP calibra su contador tras el encuentro y activa la fuente
local cuando un lote solicita desalojo. Los AP abren IF durante su espera de
IPI y mientras ejecutan hilos nuevos. Quedan pendientes la reclamación de
memoria de Limine y la tolerancia de NMI o machine check durante la transición
inicial de tablas. [Colas por AP](cooperative-scheduler.md#colas-por-ap)
