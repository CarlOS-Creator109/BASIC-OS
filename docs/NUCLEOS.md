# Varios núcleos (0654, kapi 21)

Hasta ahora BASIC-OS usaba un solo núcleo del procesador. Desde 0654 PRE2 despierta los demás al arrancar
(`smp.c`: tabla MADT de ACPI, INIT + SIPI, trampolín `smpt.asm` en 0x7000) y los usa de una de tres maneras.

```
NUCLEOS              lista los núcleos, el modo y cuántos trabajos hizo cada uno
NUCLEOS SMP          (o NUCLEOS TODO) cualquier tarea en cualquier núcleo
NUCLEOS AYUDANTES    el núcleo 0 es el sistema; los demás ayudan con cálculos (el de serie)
NUCLEOS UNO          como antes: un solo núcleo
```

El modo se guarda en el sector de configuración (con el teclado, la letra y el monitor) y se aplica **al
reiniciar**. Si con el modo guardado la máquina no arranca bien, **mantén ESC al arrancar**: esa vez usa un solo
núcleo y puedes escribir `NUCLEOS UNO`.

## AYUDANTES (el modo "clásico" de BOS)

El núcleo 0 hace todo lo de siempre. Los demás duermen hasta que alguien reparte un trabajo con
`K->cpu(CPU_RUN, fn, arg, n)` (ver KAPI.md): cada uno toma pedazos hasta que se acaban. Hoy lo usan:

- **El escritorio**: los fondos B 3D, MAR y COMPUTADORA se pintan por franjas en todos los núcleos.
- **La pantalla** (`fb.c`): al pasar la imagen del escritorio (8 bits) al framebuffer de 32 bits, las filas se
  reparten si el pedazo es grande.

Es el modo más seguro: el kernel sigue siendo de un solo núcleo; los ayudantes nunca lo tocan.

## SMP (como Linux al principio)

Las tareas (`K->task(TASK_NEW, ...)`, por ejemplo NetSurf) corren en el núcleo que esté libre, varias a la vez de
verdad. Para no reescribir el kernel entero con candados, hay **un candado grande** (como Linux 2.0):

- El código de los programas corre sin candado, en todos los núcleos a la vez.
- El código del kernel lo corre un núcleo a la vez. Toda llamada `K->...` (y las de WTK) pasa por una "puerta"
  que toma el candado y lo suelta al volver (`smp.c`, `bkl_gate_common`). Las funciones con más de 6
  argumentos funcionan igual: la puerta no mueve la pila.
- El candado se suelta al ceder la CPU (`task_yield`), al dormir (`hlt`), mientras corre un programa de RUNBIN y
  mientras corre ring 3.
- La tarea 0 (BASIC, el escritorio, ring 3, las llamadas a la BIOS) se queda en el núcleo 0.
- Cada núcleo tiene su reloj (LAPIC a 1000 Hz) para quitarle la CPU a un programa si hay otra tarea esperando.
- Los trabajos de `CPU_RUN` también funcionan: los toman los núcleos que estén libres o esperando el candado.

Probado en QEMU con 1, 2, 4 y 8 núcleos: escritorio, fondos, DOOM en ventana, BusyBox, DNS y descargas de ring 3,
y 6 tareas de cálculo (con 4 núcleos hicieron 2.65 veces más trabajo que en AYUDANTES).

**Lo que todavía no va en paralelo:** los procesos de ring 3 (siguen todos en el núcleo 0) y las apps de ventana del
escritorio (corren como parte del escritorio). Es lo siguiente si se quiere más.

## Detalles

- Lo primero que hace el kernel (`smp_park`) es mandar un INIT a los demás núcleos, aunque el modo sea UNO: la
  BIOS los deja durmiendo en un bucle en 0x10000 (SeaBIOS), donde se carga el kernel, y si despertaban corrían basura.

- Solo 64 bits. El sistema de 32 bits sigue con un núcleo (`K->cpu(CPU_COUNT)` = 1 y `CPU_RUN` es un `for`).
- Si el firmware dejó el LAPIC en modo x2APIC o apagado, se queda con un núcleo.
- Hasta 16 núcleos. Pilas de 256 KB cada uno, en el banco de RAM "NUCLEOS" (ahí van también su GDT y su TSS).
- `GS` apunta a los datos de cada núcleo (`gs:0` = su número). La BIOS y ring 3 lo cambian; se repone al volver.
- El bss y la pila del kernel no pueden pasar de 0x300000 (ahí se carga GUI.SYS): ahora `linker.ld` lo revisa al
  enlazar, porque al crecer el kernel pisaba el escritorio sin avisar.
