# Hito 14 · Invalidación TLB remota

Las operaciones `vmm_protect` y `vmm_unmap` en la raíz compartida esperan
a que cada AP confirme su `INVLPG`. El BSP invalida su propia traducción y
envía una IPI dirigida en el vector `0xe2`. El handler del AP publica un
acuse en memoria después de invalidar. El BSP permanece con IF=0 durante
el intercambio y devuelve tablas vacías al PMM tras recibir todos los acuses.
[Contrato de VMM](virtual-memory.md#activación-y-tlb)
· [Contrato de la IPI](interprocessor-interrupts.md#invalidación-tlb)

El cambio de permisos usa `LOCK CMPXCHG` en MASM para mantener los bits
accessed y dirty que pueda actualizar el hardware. Una asignación nueva
conserva el `INVLPG` local. Sus traducciones remotas podrán obtenerse en
el próximo recorrido de tablas porque el retiro anterior ya las invalidó.

## Verificación

- `tools/Test-Matrix.ps1 -IncludeIntel` comprueba PE32+ sin imports, pruebas
  hospedadas, clang-format, clang-tidy, ASan/UBSan y arranque con MSVC y
  clang en Debug/Release más ICX Release. Pasaron los 60 escenarios QEMU
  de la matriz.
- QEMU exige dos lecturas correctas por AP y cinco confirmaciones por AP.
  La prueba lee primero la página A a través de un alias, retira el mapeo,
  obtiene la misma página física del PMM y la rellena con un tercer valor.
  Luego mapea la página B en el mismo alias y comprueba que todos los AP
  leen B. La segunda página virtual mantiene la tabla residente durante el
  remapeo. La comprobación final retira ambas hojas y revisa la contabilidad.
  Con 32 CPU se verificaron 62 lecturas remotas y 155 acuses.
- El test hospedado inyecta una actualización de accessed y dirty entre
  la lectura y la comparación atómica. Comprueba la PTE resultante, el orden
  de la invalidación local y remota y la devolución posterior de las tablas.
- Se usaron dos imágenes experimentales separadas para comprobar el camino
  de fallo. Si el AP 1 publica el acuse sin ejecutar `INVLPG`, lee el valor
  de la página A reutilizada y el arranque se detiene con `VMM:TLB:FAIL:READ`.
  Si ejecuta `INVLPG` y omite el acuse, el BSP expira con `VMM:TLB:FAIL:ACK`
  antes de devolver la página A. Las imágenes de producción conservan
  el handler íntegro.

La raíz sigue siendo única, de cuatro niveles, con PGE y PCID desactivados.
El BSP es el único escritor del VMM y los asignadores. El ensayo corresponde a
QEMU con TCG. La siguiente dependencia es preparar planificación de hilos por
CPU y establecer la propiedad de las estructuras compartidas.
