# Ventanas desde Ruby: el módulo `WTK` (0007)

Con el paquete RUBY, un programa `.RB` puede abrir una **ventana del escritorio** con los controles de WTK 2 (los
mismos de CALC, MEZCLA, ARCHIVOS y CONFIG). Hay que correrlo en una **TERMINAL** del escritorio:

```
RUBY "HD0.1:/HOME/BOS/VENTANA.RB"
```

`VENTANA.RB` viene de ejemplo en `/HOME/BOS` (con `make super PREINST=todo`, o bajando RUBY con PKG).

## La idea

```ruby
clics = 0
WTK.ventana("HOLA", 320, 160) do |v|            # el bloque se llama AL ABRIRSE: aquí se ponen los controles
  e = v.etiqueta 10, 10, "SIN CLICS"
  v.boton(10, 40, 120, 26, "CLIC") { clics += 1; v.texto(e, "CLICS: #{clics}") }
  v.boton(140, 40, 120, 26, "SALIR") { v.cerrar }
end                                             # aquí se queda hasta que la ventana se cierra
puts "dieron #{clics} clics"
```

- `WTK.ventana(título, ancho, alto, redimensionable = false) { |v| ... }` abre la ventana y **espera** a que se cierre
  (con la X, con Esc, con `v.cerrar` o con Esc en la terminal). Después el programa sigue. Una ventana por programa.
- Los bloques de los controles (clic, Enter, cambio...) corren cuando pasa algo. Si un bloque lanza un error, la ventana
  se cierra y el error sale en la terminal como cualquier otro.
- Cada control devuelve su **número** (id) para cambiarlo después.
- Coordenadas en píxeles desde la esquina de arriba a la izquierda del interior de la ventana (debajo de la barra de
  menús, si hay menús). Todo en mayúsculas sale mejor: es la letra del sistema.

## Controles

| Método | Qué es | El bloque recibe |
|---|---|---|
| `v.etiqueta x, y, "texto"` | texto fijo | — |
| `v.boton(x, y, ancho, alto, "texto") { }` | botón | nada |
| `v.casilla(x, y, "texto", marcada = false) { \|si\| }` | casilla | `true`/`false` |
| `v.radio(x, y, "texto", grupo, valor) { \|elegido\| }` | opción de un grupo (0-7) | el valor elegido del grupo |
| `v.caja(x, y, ancho, "inicial", max = 127) { \|texto\| }` | caja de texto (una línea) | el texto, al pulsar Enter |
| `v.lista(x, y, ancho, alto, ["A", "B"]) { \|i, como\| }` | lista | el renglón y `:cambio` o `:abrir` (doble clic / Enter) |
| `v.barra(x, y, ancho, alto, max = 100)` | barra de progreso | — |
| `v.deslizador(x, y, ancho, alto, max = 100, inicial = 0) { \|n\| }` | deslizador | el valor |
| `v.marco(x, y, ancho, alto, "título")` | recuadro con título | — |
| `v.visor(x, y, ancho, alto, "texto largo")` | texto de varias líneas con barra | — |
| `v.lienzo(x, y, ancho, alto) { \|d\| ... }` | dibujo libre (ver abajo) | el lienzo, para dibujar |
| `v.menu("ARCHIVO", ["NUEVO", "SALIR"]) { \|i\| }` | menú arriba de la ventana (hasta 8) | el número de la opción |

## Cambiar controles y la ventana

| Método | Hace |
|---|---|
| `v.texto(id)` / `v.texto(id, "nuevo")` | lee o cambia el texto (en una caja, lo escrito; en un visor, todo) |
| `v.valor(id)` / `v.valor(id, n)` | casilla (`true`/`false`), lista (renglón), barra, deslizador, radio (el del grupo) |
| `v.items(id, [...])` | cambia los renglones de una lista |
| `v.mostrar(id, sí)`, `v.ocultar(id)`, `v.activo(id, sí)`, `v.desactivar(id)` | ver / habilitar |
| `v.color(id, tinta, fondo = -1)`, `v.foco(id)`, `v.mover(id, x, y, ancho, alto)` | aspecto y lugar |
| `v.ancla(id, :ancho, :alto, :derecha, :abajo, :raton)` | qué hace al redimensionar (`:raton`: el lienzo recibe el ratón sin botones) |
| `v.al_clic(id_lienzo) { \|x, y, botones\| }` | el ratón en un lienzo (botones: 1 izquierdo, 2 derecho) |
| `v.al_tecla { \|k\| }` | teclas (devuelve `true` si te la quedas; sin esto, Esc cierra) |
| `v.cada(ms) { }` | algo cada tantos milisegundos (relojes, animaciones) |
| `v.al_cerrar { }`, `v.al_cambiar_tamano { \|w, h\| }` | al cerrarse / al redimensionarse |
| `v.redibujar`, `v.aviso("texto")`, `v.titulo("t")`, `v.fondo(color)`, `v.tamano`, `v.cerrar` | la ventana |

## Dibujar en un lienzo

El bloque del lienzo se llama cada vez que hay que pintarlo (al abrirse, y después de `v.redibujar`). Ahí `d` tiene:

`d.limpiar(color)`, `d.rect(x, y, w, h, color)`, `d.marco(x, y, w, h, color)`, `d.punto(x, y, color)`,
`d.linea(x0, y0, x1, y1, color)`, `d.circulo(x, y, radio, color, relleno = false)`,
`d.texto(x, y, "texto", tinta, fondo = WTK::NINGUNO)`, `d.ancho`, `d.alto`.

Colores: `WTK::NEGRO`, `BLANCO`, `ROJO`, `CIAN`, `MORADO`, `VERDE`, `AZUL`, `AMARILLO`, `NARANJA`, `CAFE`, `ROSA`,
`GRIS_OSCURO`, `GRIS`, `VERDE_CLARO`, `AZUL_CLARO`, `GRIS_CLARO` (los 16 del C64), y los del tema: `CARA`, `TEXTO`,
`PAPEL`, `ACENTO`. También cualquier número de la paleta (0-254).

## En inglés

Todo tiene su nombre en inglés: `WTK.window`, `label`, `button`, `check`, `input`, `list`, `progress`, `slider`, `box`,
`textview`, `canvas`, `on_click`, `text`, `value`, `show`/`hide`, `enable`/`disable`, `anchor`, `redraw`, `message`,
`title`, `close`, `on_key`, `every`, `on_close`, `on_resize`; en el lienzo `fill_rect`, `frame`, `pixel`, `line`,
`circle`, `text`, `clear`, `width`, `height`; y los colores `WTK::BLACK`, `WHITE`, `RED`...

## Cómo funciona por dentro

`tools/ruby/mruby-bos/src/wtk.c`. El programa de Ruby corre dentro de la terminal (BASIC ocupado); `WTK.ventana` publica
la ventana con el WTK del kernel (`K->wtk`) y se queda en `K->sleep`. Mientras, el escritorio sigue vivo y, como BASIC
está ocupado, la toma él mismo (`sys/gui.c`, en `service()`) en vez de esperar a que vuelva un `launch`. Los avisos de
WTK llegan a funciones de C que llaman al bloque de Ruby con `mrb_protect_error`, así un error no salta por encima del
escritorio. Cada vuelta del kernel deja FS y SSE como los quiere musl (`bos_after_kernel`).
