# Tema 98BOS, fondo W98 y arreglos del escritorio

Un homenaje a los escritorios de finales de los 90: ventanas grises, títulos azul marino y fondo verde azulado.
**Hecho en la 0008. Solo colores.** El logo, las nubes, los iconos y los sonidos de Microsoft no se copian: los iconos siguen siendo los
de BOS.

## El tema 98BOS

`TEMA 4`, o en CONFIG → PANTALLA. Está en `temas[]` de `vga.c`. El gris oscuro es `0x42` y no negro para que la cara de
las ventanas (índice 26, a 10/15 de la rampa) quede exactamente en `#C0C0C0`. El nombre tiene que ser idéntico en
`sys/config.c`: CONFIG los compara para marcar cuál está puesto.

El degradado del título va de arriba a abajo, como en los demás temas de BOS; en el original iba de izquierda a derecha.

## El tema 98BOS2

`TEMA 5`, o en CONFIG. Los mismos colores que 98BOS, pero cambia el escritorio entero (`tema_mira` en `sys/gui.c`):

- **Fondo**: pone W98. Se puede cambiar por otro después. Al dejar el tema regresa el fondo que había (`ANTES98=` en
  `DESK.CFG`), salvo que hayas puesto otro a mano.
- **Marco**: siempre el gris del tema, nunca el color del fondo, aunque BORDE DEL FONDO esté marcado.
- **Nombres de los iconos**: sin caja a la vista, sobre el verde azulado; con el ratón encima se ponen azul marino.

El escritorio lo reconoce por el nombre, que tiene que ser igual en `vga.c`, `sys/gui.c` y `sys/config.c`.

## El fondo W98

Color liso `#008080`, el número 14 en `DESK.CFG`. Los fondos nuevos van siempre al final, para no cambiarle a nadie el que
tenía. El color no está en la paleta: se le presta el índice 250, que solo usa el fondo COMPUTADORA, y se le devuelve al
cambiar de fondo (`w98_pal` en `sys/gui.c`).

## El anillo de la pantalla

El color de alrededor es el campo `borde` de cada tema. Con el escritorio abierto, el fondo puede poner otro (`borde_pon`
en `sys/gui.c`); W98 usa el suyo, así que no se ve ninguna orilla. Manda, en este orden: `POKE 53280`, el fondo, el tema.
`BORDE=0` en `DESK.CFG` (la casilla de CONFIG) deja siempre el del tema.

## Zona horaria

El reloj de la placa puede estar en UTC (QEMU, Linux) o en hora local (Windows). `ZONA -6` pone la zona y `ZONA UTC` o
`ZONA LOCAL` dice cómo está la placa. También en CONFIG → FECHA Y HORA.

| Reloj de la placa | Lo que se muestra | Lo que recibe anillo 3 |
|---|---|---|
| UTC | placa + zona | placa |
| hora local | placa | placa - zona |

- Se guarda en el sector de ajustes: bytes 17 y 18 (minutos, con signo) y 19 (1 = hora local).
- Sin horario de verano: casi todo México ya no lo usa. En Tijuana y otras ciudades de la frontera, y fuera de México, hay
  que cambiar la zona a mano dos veces al año.
- La línea `-rtc base=localtime` de QEMU ya no hace falta. Si la dejas, usa `ZONA LOCAL`; si no, la hora sale corrida.
- `date` en anillo 3 muestra UTC. Falta darle la variable `TZ` a los programas (`build_stack` en `user.c`).

## Más adelante

- [ ] `TZ` en anillo 3
- [ ] Que la lista de fondos de CONFIG abra en el fondo puesto (hoy hay que bajar para ver W98)
- [ ] Tuberías 3D como protector de pantalla, con código propio
- [ ] Alt+Tab
- [ ] Copiar y pegar entre programas
- [ ] Papelera
