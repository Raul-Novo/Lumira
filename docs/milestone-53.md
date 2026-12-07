# Hito 53 · Ajuste de ventanas a los bordes

Al arrastrar una ventana por el título, el escritorio muestra una guía
violeta translúcida con el contorno redondeado de la demo. Soltar dentro
de la zona superior maximiza. Soltar en un lateral coloca la ventana en
la mitad correspondiente. La zona superior tiene prioridad en las esquinas.

Los umbrales de 54 píxeles lógicos arriba y 24 en los laterales se proyectan
a la escala del escritorio. La guía y la ventana comparten destino. Las
mitades usan el margen de maximización de 9 píxeles lógicos y un hueco de
8 píxeles entre ellas. Ambas barras quedan accesibles.

## Contrato de la sesión

- La guía aparece cuando el movimiento supera el umbral de clic del
  título. La sesión evalúa la posición final, incluido el movimiento de
  un paquete PS/2 de liberación. Salir de la zona borra la guía.
- Las ventanas ajustadas conservan el rectángulo flotante anterior al
  arrastre. Tirar del título de una mitad recupera ese tamaño bajo el
  puntero y conserva la posición relativa del agarre. Maximizar mediante
  el botón y restaurar conserva el ajuste lateral. Minimizar y cambiar de
  espacio conservan la colocación.
- Esc, el cambio de espacio y el reinicio del transporte cancelan la
  colocación pendiente. Un arrastre ya iniciado conserva la posición
  flotante que había alcanzado.
- Un lateral solo ofrece ajuste si cabe el ancho mínimo de la ventana
  a la escala activa. Configuración y Pantalla requieren 360 píxeles
  lógicos e Información del sistema requiere 576. La zona superior sigue
  disponible cuando las mitades son demasiado estrechas.
- El compositor repinta el rectángulo anterior y el nuevo al cambiar el
  destino. Compone la guía sobre las ventanas y debajo de los menús y el
  puntero. La guía no toma el foco ni recibe eventos.

## Verificación

```powershell
.\tools\Build.ps1 -Target test
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -CpuCount 4 -DesktopScale 150
.\tools\Run-Qemu.ps1 -Variant msvc/Release -Capture -CpuCount 4 -Resolution 1600x900 -DesktopScale 200 -ReducedMotion
.\tools\Test-Matrix.ps1 -IncludeIntel
```

La prueba hospedada comprueba los márgenes a escala, la guía superior,
su retirada al perder entrada y la geometría restaurada. QEMU compara
el contorno y el tinte de la guía, su retirada al salir de la zona, ambas
mitades y el tamaño que recupera Configuración al soltarla del lateral.
También verifica la prioridad del borde superior en la esquina y omite
las mitades cuando la escala impide que quepa la ventana.
Las capturas `*-snap-preview.png` y `*-snap-right.png` se guardan en
`build/reports/<toolchain>/<config>/`. La segunda corresponde a los modos
en los que cabe una ventana en media área de trabajo.

La matriz completó cinco variantes PE32+ con MSVC, Clang e Intel,
19 arranques de prueba y 46 fallos controlados. Once perfiles gráficos
verificaron 43 estados cada uno. El perfil de 1024 × 768 al 150 % verificó
37 estados, incluido el ajuste superior con los laterales deshabilitados.
También pasaron clang-format, clang-tidy, ASan y UBSan.
