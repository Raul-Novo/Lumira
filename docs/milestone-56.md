# Hito 56 · UTC nativo en el escritorio

Los dos relojes y el calendario de Lúmira toman el minuto UTC del cliente
del reloj en Ring 3. Durante el arranque, ante una referencia UTC ausente
o si la muestra caduca, el escritorio proyecta la referencia de Limine
con HPET. Si ninguna fuente está disponible, el calendario queda sin UTC.

## Contrato de la muestra

- El cliente adjunta el tiempo monotónico que consultó antes de abrir el
  servicio. La petición al servicio sigue devolviendo el minuto escalar.
  El informe al supervisor contiene dos `uint64_t` little-endian, el minuto
  Unix y el instante de solicitud. La ABI nativa sigue en la versión 8.
- El supervisor valida el formato y el rango. Una muestra caduca tres
  segundos después de la solicitud, incluido el tiempo que pasó en la
  cola. Un informe sin referencia UTC revoca la muestra. Los informes
  escalares de versiones anteriores siguen disponibles para diagnóstico.
- El escritorio posee un evento compartido. El supervisor lo señala al
  cambiar el minuto o su disponibilidad. La IRQ de entrada señala el
  mismo evento. Con las IRQ desactivadas, el escritorio copia la muestra
  y decide el siguiente plazo antes de pintar. El supervisor nunca entra
  en el compositor. Al terminar el supervisor se señaliza el evento para
  que el escritorio pueda liberar su pila incluso si está en reposo.
- Un informe repetido del mismo minuto renueva su plazo de validez. El
  escritorio se despierta al alcanzar el plazo anterior para comprobar
  la vigencia, sin redibujar el minuto cuando se mantiene. Si deja de
  haber informes, el plazo permite volver al reloj del kernel incluso
  mientras la instancia nativa sigue activa.

La referencia UTC se fija en el arranque. Los cambios manuales de hora,
las zonas horarias y la cancelación de procesos que se queden activos y
dejen de responder quedan pendientes.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -CpuCount 2 -Resolution 1600x900 -ClockRollover
.\tools\Run-Qemu.ps1 -Capture -ClockServiceProfile Exiting -ReducedMotion -CpuCount 4
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada usa fechas distintas para el reloj nativo y el del
kernel. Comprueba la elección de fuente, la caducidad exacta, el rechazo
de marcas futuras y la lectura de informes escalares y truncados.
QEMU exige que el primer informe despierte al escritorio sin entrada.
En el perfil de medianoche captura el calendario y ambos relojes después
de pasar del 29 de febrero al 1 de marzo mediante una muestra nativa.
`Exiting` comprueba la vuelta al respaldo. `Legacy` arranca con el respaldo
desde el inicio. `Absent` cruza la medianoche con el respaldo y sin el
servicio instalado.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba, 46 fallos controlados y trece perfiles gráficos.
También pasaron clang-format, clang-tidy, ASan y UBSan.
