# Privilegios: objetivo y etapa transitoria

El objetivo conserva kernel en Ring 0, drivers en Ring 1, servicios privilegiados
en Ring 2 y aplicaciones en Ring 3. El arranque de prueba ejecuta un fragmento
acotado en Ring 3, con su propia raíz y memoria de kernel en páginas supervisor.
En el BSP, el temporizador puede desalojar y reanudar un contexto de usuario.
El sistema ordinario y los drivers actuales se ejecutan en Ring 0.
[Prueba de primer contexto de usuario](milestone-30.md) · [Planificación Ring 3](milestone-31.md)

En x86-64 la paginación distingue accesos supervisor (CPL 0, 1 y 2) de accesos
usuario (CPL 3). El bit U/S no separa Ring 0 de Ring 1 o Ring 2. Colocar un driver
en CPL 1 con las tablas del kernel puede impedir ciertas instrucciones privilegiadas,
pero no le impide leer/escribir páginas supervisor según sus permisos. La
segmentación en modo de 64 bits tampoco proporciona límites independientes
equivalentes a espacios de direcciones. Véase el
[Intel SDM, volumen 3A, protección y paginación](https://cdrdv2-public.intel.com/874249/253668-090-sdm-vol-3a.pdf).

Una implementación futura de los cuatro anillos requerirá diseñar espacios de
direcciones, cambios de CR3 controlados, mapeos mínimos de entrada, puertas de
privilegio, pilas, TSS, IOPL/I/O bitmap y validación de buffers. DPL, RPL y CPL
controlan transiciones pero no sustituyen permisos de memoria. El código de
transición no puede dejar expuestas tablas de páginas o datos privilegiados.
DMA requiere además IOMMU; los anillos no protegen de un dispositivo que escribe
memoria. Esto es investigación pendiente, no una solución implementada.

El diseño inicial no habilitará Ring 1/2 antes de demostrar esas propiedades con
pruebas negativas. Separar procesos en Ring 3 o virtualizar drivers son alternativas
que se pueden evaluar, pero no constituyen un cambio aceptado del objetivo.

En ARM64, EL0, EL1, EL2 y EL3 son niveles de excepción con funciones típicas de
aplicaciones, sistema operativo, hipervisor y firmware/monitor seguro. No hay
correspondencia directa con los cuatro anillos ni garantía de que el OS sea dueño
de EL2/EL3. Los regímenes de traducción y las transiciones deben diseñarse para esa
arquitectura. Véanse el [modelo de excepciones de Arm](https://support.arm.com/documentation/102412/0103/Privilege-and-Exception-levels)
y las [excepciones síncronas](https://support.arm.com/documentation/102412/0103/Exception-types/Synchronous-exceptions).
El port ARM64 todavía no existe.
