# 0008 Release final (23 de diciembre de 2026)

Sigue a la 0007. Notas para bajar y probar: `docs/RELEASE-0008.md`. El plan está en `docs/PLAN.md`.

* **Logo nuevo**: la B dentro de una ventana del sistema (`docs/LOGO.md`), con icono `BOS.ICB`. Está en el arranque,
  el botón INICIO, el cubo B 3D, el fondo COMPUTADORA, `BASICOS.PNG`, `LOGOGIRA.GIF` y el hub.
* **Pantalla de arranque con el logo nuevo**, ondeando como antes. Del 24 de noviembre al 1 de enero lleva un **gorro rojo**,
  según la fecha de aquí (UTC + `ZONA`; en 32 bits, la fecha de la placa).
* **El anillo de la pantalla cambia de color**: cada tema trae el suyo y los fondos pueden poner otro (PLASMA, FUEGO,
  GALAXIA, AURORA y TUNEL lo mueven; con una foto es el promedio de su orilla). CONFIG → BORDE DEL FONDO lo apaga.
  `POKE 53280` sigue mandando hasta el siguiente `TEMA`.
* **TLS más estricto**: BN rechaza certificados vencidos o que todavía no valen, y los firmados por alguien que no es una
  autoridad (antes, quien tuviera un certificado de su propia página podía firmar uno para cualquier otra y salía
  `VERIFICADO`). No reintenta con un certificado malo. Si el reloj está mal, avisa y sigue sin confirmar la identidad.
  Prueba: `make bn-cert-test`.
* **BN cancela si no sabe con quién habla**: antes, un certificado hecho en casa solo daba un aviso y seguía. Ahora no se
  abre, y tampoco se intenta por iPXE. Para un servidor tuyo: `BN "confiar miserver.local:8443"` enseña la huella y pregunta;
  `BN "olvidar miserver.local"` lo quita. Se guarda en `/ETC/TLS.CFG` y vale solo para ese certificado: si cambia, hay
  que aceptarlo otra vez. Sin `ROOTS.DER` no se revisa nada, como antes.
* **Purple Display** (`docs/PURPLE-DISPLAY.md`): el "ERROR GRAVE" es ahora una pantalla morada completa que dice en español
  qué pasó, en qué función y desde dónde. Para los demás núcleos, copia todo al puerto serie (`-serial stdio`) y con una
  tecla reinicia. Los nombres de función se cargan al arrancar con 768 MB de RAM o más. Solo 64 bits.
* **`CRASH 0|6|13|14`**: truena el sistema a propósito para probarla. Solo root.
* **BOSFS** (`docs/BOSFS.md`), la mejora de BFS y **el sistema de archivos por defecto**, con atributos como los de BeOS/Haiku y grupos como los de XFS: grupos de 128 MB, fechas, atributos, CRC32C en los metadatos y
  volúmenes que crecen solos al agrandar la partición. INSTALL y `make super` lo usan.
  **Los discos BFS siguen sirviendo**, leer y escribir. El BASIC de 32 bits lee BOSFS pero no escribe en él. Para usar el BFS de
  antes: opción 2 de INSTALL o `make super DISK_FS=bfs`.
* **Atributos**: `ATTR "F"`, `ATTR "F","AUTOR"`, `ATTR "F","AUTOR","CARLOS"` y `FIND "AUTOR=CAR*"`. PKG guarda la versión de
  lo que instala y dice de cuál a cuál pasó. Por la kapi, `FSOP_ATTR_*` y `FSOP_FIND`.
* **`DISCO AHCI ESCRIBE`**: las escrituras también van por AHCI, después de una prueba. Antes solo las lecturas.
* `ls -l` de anillo 3 muestra la fecha de verdad de cada archivo en BOSFS.
* INSTALL: FAT32 y FAT16 son ahora las opciones 3 y 4.
* `tools/mkbfs`: `--bfs` (ahora crea BOSFS si no dices nada), `attr`, `buscar` y `crecer`. Pruebas: `make bosfs-test`; disco: `make bosfs`.
* **Tema 98BOS** (`TEMA 4` o CONFIG) y **fondo W98**, verde azulado liso. **98BOS2** (`TEMA 5`) cambia el escritorio entero:
  pone el fondo W98, deja el marco gris del tema y los nombres de los iconos sin caja, azules con el ratón encima.
* **Zona horaria**: comando `ZONA` y lista en CONFIG → FECHA Y HORA. La barra muestra la hora de tu zona, y anillo 3 recibe
  siempre UTC. De fábrica, `ZONA 0` con la placa en UTC: igual que antes. Solo 64 bits.
* **kapi 26** (64 bits): `K->net_state` 7 a 11, la zona y la hora; y 12, el color del anillo (también en 32 bits). `K->fsop` 7 a 11, atributos; y `FSOP_FORMAT` con `spec2 = "BOSFS"`.
* Las opciones de una sola elección (`wt_radio`) son redondas; las casillas siguen cuadradas.
* Arreglo: en la pantalla de arranque, los mensajes largos se salían por la derecha y dejaban puntos sin borrar.
* Arreglo: el título de una ventana sin foco y la ventana activa en la barra casi no se leían.
* Arreglo: al cambiar de tema con un fondo quieto (LISO, AZUL), la barra y los marcos se quedaban con los colores de antes.
* El kernel de 32 bits se compila con `-Oz` (gcc 12 o más nuevo): la 0007 cabía por 8 bytes; además `/SYS` empieza 16 sectores después, así
  que el tope pasó de 306 a 322 sectores.

# 0007 Release final (19 de diciembre de 2026)

Sigue a la 0654, que cuenta como la 0006. Notas para bajar y probar: `docs/RELEASE-0007.md`.

* **COSMOS sigue redirecciones** (301, 302, 303, 307 y 308, hasta 6 saltos): `es.wikipedia.org/wiki/mexico` ya llega a
  `México` en vez de dar "0 bytes", y la barra de dirección y el historial se quedan con la URL final.
* **El C64 emula en el segundo núcleo**: con 2 núcleos o más, cada cuadro se emula en otro núcleo mientras el escritorio
  sigue en el 0 (nuevo `K->cpu(CPU_FONDO)` / `CPU_LISTO`: un trabajo en otro núcleo sin esperar). DOOM no: su motor lee
  el WAD y manda sonido a media actualización, no es cálculo puro.
* **BASIC más rápido** (otro ~17 %): la comparación de la primera letra de cada palabra clave va en línea; antes cada
  una de las ~150 pruebas de la cadena de comandos era una llamada a función.
* **MIDI.APP**: reproductor de `.MID` (General MIDI, tipo 0 y 1) con síntesis propia, sin bancos de sonido; los 16
  canales con su instrumento y nivel. Doble clic en un `.MID` de ARCHIVOS o la lista de `/MUSICA` (trae The Drunken
  Sailor de ejemplo). Tecla I en el escritorio.
* **Ranuras propias** para MEZCLA, C64, TECLA, CONFIG y MIDI: eran ELF sin ranura y se cargaban todas en la misma
  (0x400000, la de PONG); abrir dos de ellas a la vez pisaba el código de la otra.
* **Disco por AHCI** (`DISCO AHCI`): lee los discos SATA directo por la controladora, con DMA, sin bajar a modo real ni
  parar los otros núcleos. Ya funciona con la imagen super (su gancho de la INT 13h lleva la firma `SUP` y el kernel lee
  de ahí dónde empieza cada zona). Solo engancha si los datos coinciden con la BIOS; las escrituras siguen por la BIOS.
  Queda guardado. Solo 64 bits.
* **Sockets TCP que se quedan abiertos** en anillo 3: `connect` conecta, `write` manda al momento, `read` da lo que
  haya llegado y `poll`/`select` avisan cuando llega algo. Antes solo había pregunta-respuesta (sirve para wget, no
  para un chat). BN guarda la conexión en el banco de la tarjeta entre llamadas (`TCP-ABRE`, `TCP-MANDA`, `TCP-LEE`,
  `TCP-CIERRA`). Una a la vez; las demás siguen como antes. Nuevo `/BIN/NC.ELF`, un netcat: `RUN3 "HD0:/BIN/NC.ELF","HOST PUERTO"`.
* **Kit de desarrollo** (`make sdk` → `build-sdk/BOS-SDK-0007.tar.gz`): cabeceras, libc, `bos-gcc`, `mkbfs` y `mkreloc`
  estáticos, docs y ejemplos (ventana con WTK `MIDEMO`, C con `main`, anillo 3 con musl, Ruby, Python y BASIC) para
  hacer programas sin el árbol entero. Ver `tools/sdk/LEEME.md`.
* **Iconos de /APPS**: el escritorio solo miraba los primeros 12 `.BIN` de `/APPS` (con o sin icono); con la tienda
  entera instalada, los que venían después no salían. Ahora mira hasta 64 y pone hasta 20 iconos.
* **Python**: MicroPython 1.24.1 como programa de anillo 3 (`/BIN/PYTHON.ELF`, musl, `make python`). Comando `PYTHON`
  (interactivo) y `PYTHON "X.PY args"` (busca en la carpeta actual y en `/HOME/BOS`). Ejemplos `HOLA.PY`, `ADIVINA.PY`,
  `WEB.PY` (HTTP con socket). Ver `docs/PYTHON.md`.
* **Ventanas desde Ruby**: módulo `WTK` en mruby (botones, listas, casillas, radios, cajas, deslizadores, barras, menús,
  visor y lienzo para dibujar). `WTK.ventana(...) { |v| ... }` desde un `.RB` en una TERMINAL; el escritorio toma la
  ventana aunque no venga de un `launch` (BASIC ocupado). Ejemplo `VENTANA.RB`; todo en `docs/RUBY-WTK.md`.
* **Fondos nuevos**: GALAXIA, AURORA y TÚNEL (en `gui_fx.h`, así que también van en paralelo con FONDOFX.ELF). Van
  después de IMAGEN (números 11-13), para no cambiar el `FONDO=` que ya tenía guardado cada uno. CONFIG los lista.
* **Fondo ANDROMEDA.JPG** en `/FONDOS` (la galaxia de Andrómeda en ultravioleta).
* **CONFIG con pestañas**: PANTALLA (tema, fondo, monitor), TECLADO (ES/LA/US, guardado), RED (tarjeta, IP, PEDIR IP,
  PROBAR), NÚCLEOS (cuántos, modo de ahora y del próximo arranque) y FECHA Y HORA (el reloj de la placa en vivo; se
  puede poner). kapi 24 en 64 bits: `net_state` con las operaciones 2-6 (ver KAPI.md).
* **Archivos de verdad en el escritorio y en ARCHIVOS**: NUEVA CARPETA con clic derecho en el escritorio; RENOMBRAR
  (sobre la etiqueta) y BORRAR (con pregunta) con clic derecho en un icono de `~/DESKTOP`; arrastrar un icono sobre
  una carpeta lo mete en ella. ARCHIVOS gana CARPETA, RENOMBRAR y BORRAR; arrastrar un renglón fuera de la ventana lo
  copia al escritorio y soltarlo sobre una carpeta de la lista lo mueve.
* **Clic derecho en un archivo del escritorio** daba el menú de los programas (ANCLAR A LA BARRA): en la función del
  ratón había una variable `nx` local que tapaba a la global de `NALL`. Arreglado.
* **ERROR GRAVE con nombres de función**: después de los registros lee `KSYMS.TXT` y dice en qué función estaba (`EN:`)
  y qué funciones se ven como direcciones de retorno en la pila (`VENIA DE:`). Si la caída fue a media lectura del
  disco no lo intenta, para no atorarse. Solo en 64 bits.

# Correcciones después de la 0654 (reportes del foro, 18 de diciembre de 2026)

* **La X ya cierra el C64 y DOOM.** Esas ventanas tardan en pintar cada cuadro y un clic corto (apretar y soltar) cabía
  entero entre dos lecturas del ratón: el escritorio nunca lo veía. Ahora el kernel recuerda el clic (vga.c, `mlatch`).
* **Tildes con 2 núcleos o más.** El trampolín que despierta a los otros núcleos se copiaba a 0x7000, que está dentro
  de la fuente del sistema (0x6800-0x77FF): á, é, í, ó, ú, ñ, ¿, ¡ salían en blanco en COSMOS y en todo lo que dibuja con
  `FONT_ADDR`. Ahora smp.c guarda ese pedazo y lo devuelve en cuanto los núcleos arrancan.
* **Wikipedia ya no reinicia la máquina.** Una página como Wikipedia México pide ~46 MB en COSMOS y su montículo tenía
  27 MB; al llenarse, el parser escribía desde la dirección 0 (la tabla de interrupciones) y la siguiente lectura de disco
  reiniciaba. Ahora COSMOS.ELF pide hasta 128 MB en bancos de arriba (dejándole 3 libres a BN) y, si aun así no cabe,
  muestra el principio de la página ("La página es demasiado grande: se ve solo una parte") en vez de escribir en 0.
* La barra de estado de COSMOS ya no saca "p?gina".
* `DESKTOP` ya no arranca una ventana "publicada" por un módulo que ya salió (posible causa de un ERROR GRAVE con RIP
  basura al abrir el escritorio después de FORO).
* `K->ram(RAM_ALTO, 0, n, "NOMBRE")`: como `RAM_ALLOC` pero desde arriba de la RAM.

# 0654 Release final (17 de diciembre de 2026): C64 con SID, rendimiento, ~/DESKTOP y CONFIG

* **Emulador de Commodore 64** (icono C64, tecla K): CPU 6510, VIC-II con sprites y raster, CIAs, teclado y joystick, en
  una ventana. Open ROMs de MEGA65 de serie, o tus ROMs originales en /C64. F9 carga los .PRG de /C64.
* **SID con sonido** (c64sid.c): 3 voces, 4 ondas, ADSR, sync, ring y filtro; suena por el flujo de audio (MEZCLA: C64).
* **rbsong2prg.py**: una cancion .rbsong pasa a un .PRG (y .SID) con reproductor propio y la letra en pantalla. De
  ejemplo, DRUNKEN.PRG / DRUNKEN.SID (The Drunken Sailor). Ver README, seccion Commodore 64.
* **Reproductor de .SID** dentro del C64 (F9 o doble clic en ARCHIVOS): titulo, autor, voces y osciloscopio; sale en
  MEZCLA como "C64".
* **Rendimiento** (ver docs/RENDIMIENTO.md): `PERFIL` (perfilador por muestreo, con nombres de funcion de
  KSYMS.TXT), `MEDIR` (disco, memoria y BASIC), `TIMER` en el BASIC y **cache de disco** de 32 MB (`CACHE`): leer
  otra vez lo mismo pasa de ~430 ms a ~3 ms en QEMU.
* **BASIC 3 veces mas rapido**: las variables y asignaciones ya no se comparan contra todas las palabras clave, y
  GOTO/GOSUB buscan la linea con busqueda binaria (el FOR de MEDIR: de 870 a 290 ms).
* `super-basicos.img` y `basic-os-bfs.img` pasan de 1 GB a **512 MB** (la particion usa ~12 MB; se puede agrandar con
  `make super SUPER_BASE=1024`).
* **Arreglado: COSMOS y NetSurf no podian bajar del hub** ("no hay tarjeta e1000" / "maximo 32 MB") desde la parte 1 de
  rendimiento: la cache de disco tomaba un banco de RAM bajo, y BN necesita dos seguidos debajo de 1 GB para la tarjeta.
  Ahora la cache, PERFIL y MEDIR piden sus bancos desde arriba de la RAM.
* **`~` es la raiz del disco del sistema** y **`~/DESKTOP`** es el escritorio: lo que crees ahi (`MKDIR JUEGOS` en
  `~/DESKTOP`, o con ARCHIVOS) sale como icono, y un clic lo abre. `CD`, `LS`, `MKDIR` y `RMDIR` ya entienden rutas
  relativas y `..`; los listados (LS/DIR y ARCHIVOS) empiezan con `..`.
* **La terminal del escritorio es la del sistema** (TTY1/TTY2): mismo interprete, misma carpeta y mismo prompt.
* **CONFIG** (icono del engrane, tecla O): tema de colores, fondo y resolucion con virtio-gpu (cierra el escritorio,
  cambia la pantalla y lo vuelve a abrir). El tema ya se guarda en el disco (tambien con `TEMA n`).
* **kapi 23**: `K->tema`, `K->monitor`, `K->vgpu`.
* **kapi 22, `K->app_arg`**: abrir un archivo con una aplicacion. ARCHIVOS abre .SID y .PRG en el C64.
* Arreglos: en el C64 las CIA se paraban en las lineas malas del VIC (todo lo que va con timers, incluida la musica de
  los juegos, iba un 5% lento); el reproductor de rbsong2prg perdia pasos al escribir la letra (ahora los cuenta el
  timer B); Esc ya no cierra el escritorio si la ventana activa recibe teclas crudas (C64, Doom).

# 0654 Pre-Release 2: varios nucleos, escritorio nuevo, ISO live, sockets y todo reubicable

* **Varios núcleos** (`smp.c`, ver docs/NUCLEOS.md): BASIC-OS ya despierta los demás núcleos del procesador.
  Comando `NUCLEOS` para ver y elegir el modo (se aplica al reiniciar; ESC al arrancar = un solo núcleo):
  - **AYUDANTES** (de serie): el núcleo 0 es el sistema y los demás hacen cálculos repartidos (`K->cpu CPU_RUN`).
  - **SMP**: cualquier tarea en cualquier núcleo, con un candado grande del kernel (como Linux 2.0).
  - **UNO**: como antes.
* **Fondos animados más rápidos**: B 3D, MAR y COMPUTADORA salen de `FONDOFX.ELF` (en /SYS), compilado con gcc
  normal (-O2, SSE2) en vez de -Os sin SSE: dibuja ~1.6 veces más rápido. Además se pintan por franjas en todos los
  núcleos y solo se repinta lo que se mueve (el agua y el barco, la computadora y el piso), no la pantalla entera
  con iconos y ventanas en cada cuadro. Si falta el ELF (o es el sistema de 32 bits) se usa la copia integrada.
* La pantalla (`fb.c`) reparte entre los núcleos el paso de 8 a 32 bits cuando hay mucho que repintar.
* **kapi v21**: `K->cpu` (núcleos, `CPU_RUN`).
* Arreglo del sonido (`audio.c`): cuando la tarjeta alcanzaba al anillo (arranque lento: KVM con varios nucleos),
  el indice de escritura saltaba a "posicion + 4096" sin alinear y el siguiente pedazo de 2 KB se escribia mas alla
  del final del anillo, pisando lo que hubiera detras (la tabla de discos: EXCEPCION 13 en memcpy al leer KEYB, con el
  sonido del arranque repitiendose). Ahora el indice siempre queda en multiplo de un pedazo.
* Arreglo (con `-smp 2` o mas y KVM, y en PCs de verdad): la BIOS deja los demas nucleos dormidos en un bucle en
  0x10000 (SeaBIOS), justo donde se carga el kernel. Si uno despertaba (una SMI) corria pedazos del kernel y escribia
  en cualquier lado (se vio como EXCEPCION 13 en memcpy al leer el sector de KEYB). Ahora el kernel, lo primero que
  hace, les manda un INIT: quedan quietos hasta que smp.c los arranca.
* Arreglo: el bss del kernel de 64 bits ya llegaba a 0x2FE100 (8 KB antes de donde se carga GUI.SYS). `linker.ld`
  ahora falla al enlazar si el kernel pasa de 0x300000, en vez de que el escritorio lo pise sin avisar.

* **Escritorio nuevo** (GUI.SYS):
  - Botón **INICIO** con la B del sistema: abre un menú con todos los programas (los de la tienda con icono también),
    **FONDO DE PANTALLA**, **ORDENAR ICONOS** y **SALIR DEL ESCRITORIO**. La franja del menú lleva BASIC-OS en
    vertical, como el logo.
  - En la barra: programas **anclados** (de fábrica TERMINAL, ARCHIVOS y COSMOS), las ventanas abiertas, el
    **icono de red** (verde = con IP, amarillo = tarjeta sin IP, gris con X = sin tarjeta) y la hora.
  - **Clic derecho**: en la barra, anclar o quitar programas; en un icono, abrirlo o anclarlo; en el escritorio,
    fondo y ordenar iconos.
  - Los **iconos se arrastran** a donde quieras (se abren con un clic sin moverlos).
  - Todo se guarda en `DESK.CFG` (fondo, imagen, anclados y lugar de cada icono).
  - **Fondos nuevos**: **B 3D** (el cubo con la B del sistema en las caras y las estrellas detrás, el de fábrica),
    **MAR** (atardecer con un barquito que flota) y **COMPUTADORA** (una computadora de los 80 que gira, se prende,
    teclea `LOAD`, muestra el escritorio, la B y a Tux, y se apaga).
  - **Fondos con imagen**: PNG, JPG, BMP y **GIF animado** de la carpeta `FONDOS` de cualquier disco. Se escalan para
    cubrir la pantalla y se pasan a 188 colores con tramado. La imagen trae dos: `BASICOS.PNG` y `LOGOGIRA.GIF`.
  - La barra mide 28 pixeles (antes 24).
* **kapi v20**: `K->pal_set` (colores 67-254 de la paleta) y `K->net_state` (ver KAPI.md). BN avisa su IP.
* Créditos: Tux es de Larry Ewing, hecho con The GIMP (ver LICENSES.md).

* **Salida corta al compilar**, como el kernel Linux: `  CC      kernel.o`, `  LD      kernel.elf`... (`tools/kq`).
  `make V=1` la da completa, como antes. De paso ya no se imprime la clave del hub al armar las imagenes.

* **ISO live** (`make live`, ver docs/LIVE.md): `basicos-live.iso` de ~160 MB con el sistema, DOOM, COSMOS, la red
  e INSTALL. Arranca por emulacion de disco duro de El Torito y el kernel copia el disco entero a RAM: se puede
  guardar mientras corre y nada se queda al apagar. INSTALL lo pasa a un disco (probado: ISO -> disco nuevo -> arranca).

* **Sockets en ring 3** (ver docs/RING3.md, fase 7): AF_UNIX de verdad entre procesos, TCP por BN en modo
  pregunta-respuesta y DNS por BN (`getaddrinfo`, `nslookup` de BusyBox). BN suma los metodos `TCP` y `DNS` al modo
  raw. Programa de prueba: `/BIN/SOCKT.ELF`.
  `BUSYBOX "wget http://..."` ya funciona escrito sin Shift: en una URL se bajan el esquema y el servidor.

* **WTK 2 y las apps nativas con WTK**: CALC, MEZCLA, ARCHIVOS y PONG dejaron de dibujarse a mano. WTK suma
  deslizador, opciones de radio, visor de texto con barra, mover controles, iconos y columna derecha en listas, y
  lienzos que siguen al ratón. MEZCLA usa deslizadores (flechas, Tab, Espacio silencia), ARCHIVOS abre con doble clic
  o Enter (Retroceso sube, ESC vuelve) y su visor de texto parte renglones y se desplaza con RePág/AvPág.
  En 32 bits VGA va con `-Os` para que todo quepa en los 306 sectores.

* **NetSurf ya no se congela con páginas llenas de imágenes** (la portada de Invidious, 40 miniaturas):
  - La caché de imágenes decodificadas era de 3 MB (1/4 de los 12 MB de serie de `memory_cache_size`): cabían unas
    4 miniaturas y las demás se volvían a decodificar en cada repintado. Ahora `memory_cache_size` es 1/8 de la RAM
    libre, entre 12 y 96 MB (`bos_cache_size` en `bos_main.c`, parche 05).
  - BN: el anillo de recepción del e1000 pasa de 32 a 256 paquetes. Con 32, la ventana TCP de 64 KB no cabía, se
    tiraban paquetes y el servidor esperaba para reenviar: ~70 KB/s en red local. Ahora 40 imágenes de 100 KB bajan en
    ~1 s en vez de ~55 s.
  - BN en modo raw guarda en el banco de la tarjeta el DNS (5 min) y ROOTS.DER, que antes se repetían por cada imagen.
* **BN apaga la tarjeta antes de soltar su banco** (`net_free`). En BNM (lo que usa PKG) y en la consola soltaba el
  banco con el e1000 andando, y la tarjeta seguía escribiendo por DMA en memoria que ya era de otro: NetSurf abierto
  por PKG se caía (EXCEPCION 6/14 al principio de su código) o el paquete salía "dañado". Venía de antes; con el anillo
  de 256 descriptores pasó a pisar 4 KB y se volvió constante.
* **libc**: `setjmp.h` (`setjmp`/`longjmp` en ensamblador, más `sigsetjmp`), `gmtime_r`, `localtime_r`, y en libm
  `difftime` y `cbrt`. Duktape (el JavaScript de NetSurf) los necesita: sin ellos NetSurf no compilaba desde cero.

* **IRB y RUBY en la terminal del escritorio**: RUNBIN acepta .BIN reubicables con el escritorio abierto (los de
  antes siguen solo en la consola). **ESC corta** un programa Ruby colgado (`loop {}`): lanza `Interrupt`, IRB lo
  muestra y sigue (mruby con `MRB_USE_DEBUG_HOOK`).
* **DOOM en ventana**: con el escritorio abierto DOOM se abre en una ventana redimensionable (hueco a todo color con
  `K->overlay`, teclas crudas con `wm_keys`); sin el foco se pausa. Desde la consola sigue a pantalla completa.
  kapi 19 suma `K->gui_active()`.
* **BCC con la forma de bos-gcc** y como parte del sistema (preinstalado en /APPS, comando `BCC` en BASIC):
  `BCC "A.C B.C -DVAL=21 -O DOBLE.BIN"`, `-I` para carpetas de include, sin disco busca en /HOME/BOS, /SRC y la raíz,
  y sin disco en la salida la deja en /APPS. Sin argumentos abre `bcc>` y acepta la misma línea.
* **WTK en el kernel** (kapi 19, `wtkcore.c`): los programas con ventanas WTK solo traen su estado; el código está una
  vez en el kernel. DEMOWIN baja de 19.9 KB a 4.2 KB. `#define WTK_EMBED` para la forma de antes.
* **bos-gcc** (`tools/bos-gcc`): `bos-gcc hola.c -o HOLA.BIN` compila C normal con `main()` contra la libc de BASIC-OS
  y saca un .BIN reubicable. Pone solo la cabecera y el arranque si faltan. `-c` para Makefiles, `--sse -lm` para
  float y math.h, `CC=bos-gcc ./configure --host=x86_64-bos` para portar.

* **Todo lo de la tienda es reubicable**: MPLAY, su plugin MPLAYAV1, MRUBY/IRB/RUBY, BCC (y los .BIN que compila BCC),
  y los .BIN de bas2bin (empaquetados y nativos). Cada uno va a sus propios bancos de RAM, así que PKG, MPLAY,
  NetSurf, COMETAS y los demás pueden estar abiertos a la vez. BCC y bas2bin escriben la tabla RLOC ellos mismos;
  MPLAY, el plugin y Ruby se enlazan dos veces y pasan por `tools/mkreloc`.
* **Candado de la zona fija 0x9000000** (kapi 18, `RAM_TIENDA`, `sys/tienda.h`): un .BIN de los de antes, PKG, FORO,
  IA, PLAY y BN la toman antes de usarla. Si la tiene otro, se niegan y dicen quién es, en vez de escribir encima.
* **SAY** usa un banco prestado (antes escribía en 0xA000000, dentro de la zona fija).
* **MPLAY** carga el plugin con `K->binload` (antes iba fijo en 0xAA00000, encima de lo que bajaba PKG), le presta su
  malloc (la musl del plugin nunca arrancaba y su malloc daba direcciones locas) y deja siempre 96 MB libres para el
  plugin y los demás.
* **Zona roja**: las IRQ de 64 bits entran por un trampolín IST que respeta los 128 bytes de debajo de `rsp`. Era lo que
  rompía dav1d (AV1) y FFmpeg al azar, porque estaban compilados con gcc normal. Ahora los videos AV1 se ven.
* **fs_dir junta la lista antes de entregarla** (`fs.c`): MPLAY leía archivos desde el aviso de cada entrada y en un
  disco FAT el recorrido de la carpeta seguía con basura (entradas repetidas, y con nombres largos, el crash en
  `fat_name`/`mount_spec`). Ahora ningún programa puede romper un `K->dir` por leer dentro del aviso.
* **BN**: la descarga ya no se cortaba al llegar el FIN fuera de orden; si faltan bytes, BN lo dice y reintenta.
  La cadena de Render (GTS Root R4 firmada en cruz por GlobalSign) se verifica contra la raíz que sí está.

# Ruby, BASHTERM desde el escritorio y /APPS preinstalado (0654)

* **RUBY** (`tools/ruby/`, `make ruby`): mruby 3.3 sobre la capa Linux de MPLAY. Tres paquetes para la tienda:
  `MRUBY.BIN` (corre .rb, con ARGV), `IRB.BIN` (Ruby interactivo: variables entre lineas, bloques de varias
  lineas, historial con flechas, `_`) y el **metapaquete** `RUBY.BIN` (`Contains: [mruby, irb]`).
  En BASIC: `IRB` y `RUBY "HOLA.RB ARGS"`. El modulo **BOS** es la kapi en Ruby: `BOS.dir`, `BOS.read`,
  `BOS.write`, `BOS.basic "CLS"`, `BOS.eval`, `BOS.poll`/`getkey`, `BOS.ram`, `BOS.drives`, `BOS.sound`... y `gets`
  lee del teclado. En IRB las letras van como en un PC (sin Shift minusculas), al reves que en BASIC.
* **PKG: dependencias y metapaquetes** dentro del propio .BIN (`sys/binmeta.h`, `BIN_META(...)`): `Dependences:`
  (o `Dependencies:`) se buscan en el hub por parecido y se instalan antes; `Contains:` = metapaquete. Al subir un
  .BIN con S, su `Description:` sale como descripcion por defecto.
* **Paquetes comprimidos .PKG** (tar.gz, o .gz de un solo archivo): PKG los baja a `/.CACHEPKG`, los desempaqueta en
  `/APPS` y abre su NOMBRE.BIN. El kernel vacia `/.CACHEPKG` en cada arranque (BFS y FAT). Descompresor gzip con
  limites y CRC-32 en `sys/inflate.h`. `make pkgs` (tools/mkpkg.sh) arma un .PKG por cada .BIN de mas de 2 MB:
  MPLAY pasa de 6.7 MB a 2.5 MB. El hub acepta .PKG y subidas de hasta 16 MB desde Linux (desde BOS siguen 2 MB).
  `tools/hubsync.sh` sube los .BIN nuevos (y los .PKG en lugar de los .BIN grandes), borrando antes los viejos.
* Las imagenes grandes (super, bfs) traen **todo store/ preinstalado en /APPS** (para abrirlo sin red y subirlo al
  hub desde BOS con PKG -> S -> `HD0.1:/APPS/NOMBRE.BIN`) y los ejemplos .RB en /HOME/BOS.
* **BASHTERM desde el escritorio**: cargaba Linux en 16-64 MB, donde viven las ventanas y el fondo del escritorio
  (pool de fb.c); el escritorio seguia pintando encima del kernel recien cargado y la maquina se reiniciaba al
  saltar. Ahora pide sus propios bancos con K->ram, y antes de saltar llama a `K->handoff_prep()` (kapi 17):
  calla el sonido, apaga el DMA de los dispositivos (sonido, USB, red) y deja el PIC/PIT como la BIOS.

# Ring 3, NPA y feedback de Nomura (Main-0002)

* **Ring 3** (`user.c`, `docs/RING3.md`): programas ELF con su espacio de direcciones, syscalls estilo Linux, NPA = PID
  (1 KERNEL, 2 BASIC, 3 ESCRITORIO, programas desde el 4). `RUN3`, `NPA`, `tools/bos-user`, `ulibc/`, `user/`.
  Fase 2: varios procesos a la vez con planificador, fork/execve/wait4/kill, la shell `SH.ELF` (segundo plano con &,
  PS, KILL), funciona en la terminal del escritorio y ARCHIVOS abre los .ELF.
  Fase 3: tubos y redireccion (`ECHO hola | MAY | WC`, `>`, `>>`, `<`), dup/dup2, Ctrl+C y escritura adelantada.
* Kernel de 64 bits hasta 380 KB: SAVE en el LBA 776, ajustes del teclado en el 778, /SYS en el 2064. Super de 1 GB disperso.
* BASHTERM: teclado de Espana (es.bmap) y Linux arranca con la misma distribucion que se eligio en BASIC.
* Ring 3 fase 4: binarios de Linux con musl y **BusyBox** (ash + 69 comandos), rutas de Unix, hora real.
* La consola de ring 3 es una terminal: ANSI, UTF-8, termios (tecla por tecla), poll/select: corren vi, less, clear
  y ash con historial.
* Usuarios bos/root con permisos en el kernel, **SUDO** (BASIC de root en ring 3, `sudo` en ash, `passwd`) y **pkg**
  en ring 3 (instalar pide sudo).
* BN baja hasta 32 MB por peticion (videos grandes del hub). Version V1.4.
* Arreglado: la version de 32 bits se colgaba en la pantalla de carga (hlt sin reloj).
* `super-basicos.img` ahora mide 1 GB (particion BFS de ~1 GB; `make super SUPER_BASE=64` para la chica de antes).
  `basic.o` paso a -Os: con los GCC nuevos (Arch) el kernel con ring 3 no cabia en los 306 sectores.
* De la bitacora "En busca de Bach" de Nomura: MP3/OGG **sin extension** se reconocen por contenido (NetSurf los guarda
  en /VIDEOS con extension; MPLAY los lista aunque no tengan extension); NetSurf muestra el progreso de la descarga cada
  64 KB; el aviso de TLS de BN dice por que no esta verificado (falta ROOTS.DER); el arranque ya dice V1.3.
  (El nombre de 16 caracteres de COSMOS que perdia la extension ya estaba corregido en este arbol.)

# Novedades: instalador, PKG con disco, hub en Render y HTTPS

Resumen de todo lo agregado en esta etapa de BASIC-OS ("PC BASIC").

## 1. Resumen

| Novedad | Donde | Estado |
|---|---|---|
| Hub de programas en Render | `hub/server.py`, `render.yaml`, `store/` | Funciona (`https://basic-os.onrender.com`) |
| `INSTALL`: particion + FAT16 "BASIC-OS FS" | `sys/install.c` -> `INSTALL.APP` | Probado en QEMU |
| `PKG` guarda, ejecuta sin red, actualiza y borra | `sys/pkg.c` -> `PKG.APP` | Probado en QEMU; y contra Render real |
| Escritura de disco por BIOS (`kapi->blk`) | `blk.c`, `kapi.h`, `kernel.c` | Probado en QEMU |
| HTTPS con la cadena cruzada de Render | `tools/net/x509-cross-signed-roots.patch` | Funciona |
| Compila con GCC nuevo | `Makefile` (`-std=gnu17`), casts en `kernel.c` | Funciona |
| Kernel con mas espacio | `KSECT 224`, `/SYS` en LBA 232 | Ver aviso de compatibilidad |

## 2. Compilar

```
sudo pacman -S gcc nasm make python binutils   # Arch
make net                                       # compila NET.BIN (iPXE con HTTPS)
rm -f pc-basic-doom.img                        # NET.BIN y HUB.CFG no son dependencias de make
make pc-basic-doom.img HUB_URL=https://basic-os.onrender.com
qemu-system-x86_64 -m 256 -drive file=pc-basic-doom.img,format=raw -nic user,model=e1000
```

`-m 256` es necesario: INSTALL usa RAM desde 0xC000000 (~200 MB) y PKG hasta 0xB300000.

## 3. Mapa de la imagen (nuevo)

| LBA | Contenido |
|---|---|
| 0 | Sector de arranque (la tabla MBR en 0x1BE la anaden mkbashimg/INSTALL) |
| 1-4 | stage2 |
| 5 .. | kernel (`KSECT 224`, maximo 226 sectores) |
| 232-235 | directorio `/SYS` |
| 236-511 | datos de `/SYS` |
| 512 .. | area SAVE |
| 4096 | particion FAT16 "BASIC-OS FS" |

**Compatibilidad:** las imagenes hechas con el esquema anterior (`/SYS` mas abajo) no arrancan con el kernel nuevo. Hay que regenerarlas con `make`. Cambios en `tools/mksys.py` (`DIR_LBA, DIR_SECT, DATA_LBA, END_LBA = 232, 4, 236, 512`) y `sys.h` (`SYS_DIR_LBA 232`, `SYS_DATA_LBA 236`).

## 4. INSTALL

Comando `INSTALL` en BASIC (o `EXEC "INSTALL.APP"`), base 0x6C0000.

1. Lista los discos que ve la BIOS y pides el numero.
2. Confirmas escribiendo el nombre del disco (p. ej. `HD1`).
3. Lee a RAM los primeros 4096 sectores y toda la particion FAT16 (archivos, carpetas, nombres largos y fechas). Como esta todo en memoria, el destino puede ser **el mismo USB** del que arrancaste.
4. Crea la tabla de particiones y una particion FAT16 con etiqueta **BASIC-OS FS**. El tamano de cluster se calcula para el disco (spc 1..64, hasta 65000 clusters, particion maxima 4.160.000 sectores = ~2 GB). Se recolocan los archivos como flujo de bytes y se reparan las entradas `.` y `..`.
5. Escribe en orden: particion, kernel, y al final el sector 0. Cada bloque se relee y se compara (`wr`).

Funciones principales: `list_drives`, `load_head`, `open_source_fs`, `geometry`, `alloc`, `read_chain`, `clone_dir`, `build_fs`, `wr`, `do_write`, `mod_main`.

**Limites:** solo escribe en discos visibles por INT 13h (BIOS/legacy). El USB nativo (EHCI) y el CD son de solo lectura. No probado todavia en un USB real ni en el Vaio. **Pruebalo en una memoria USB, no en el SSD con Arch.**

## 5. API del kernel: `kapi->blk`

Campo nuevo al final de `kapi.h`:

```c
int (*blk)(const char *name, int op, unsigned long long lba, unsigned n, void *buf);
```

| op | Accion |
|---|---|
| 0 | leer `n` sectores |
| 1 | escribir `n` sectores |
| 2 | devolver el numero de sectores |
| 3 | banderas: 1 = arranque, 2 = escribible |

En `blk.c`: `bios_xfer(b, lba, n, buf, wr)` (INT 13h AH=0x42 lectura / 0x43 escritura, con buffer intermedio), `blk_write()` (rechaza USB nativo, CD y sectores que no son de 512 bytes) y `blk_api()`. En `kernel.c` el inicializador de la kapi termina con el cast `(int (*)(const char *, int, unsigned long long, unsigned, void *))blk_api`.

## 6. PKG con disco

- Si arrancaste de un FAT16 visible por la BIOS (el que crea INSTALL), cada programa se guarda en `HDn.1:/APPS/`.
- Menu: numero = ejecutar (del disco si esta, si no baja), `+N` = bajar otra vez (actualizar), `-N` = borrar, `R` = recargar lista, `U` = cambiar URL del hub, `Q` = salir.
- Sin red, PKG muestra y ejecuta lo guardado.
- El escritor FAT16 vive en `PKG.APP` (`fw_init`, `fw_wr`, `fat_set`, `fw_flush_fat`, `fw_alloc`, `fw_free_chain`, `fw_find`, `put_entry`, `fw_apps_dir`, `fw_save`, `fw_delete`). Actualiza la FAT antes que la entrada de directorio y verifica cada escritura leyendola de nuevo.
- Mapa de RAM: programa en 0x9000000, lista en 0xB000000, buzon 0xB100000, buffers del escritor 0xB200000-0xB250000, `NEED_RAM 0xB300000`.

## 7. Hub en Render

1. Sube el repo a GitHub; los programas van en `store/*.BIN` (`make store` compila `apps/*.c`).
2. En Render: **New > Blueprint** (usa `render.yaml`), o un Web Service con **Language = Python 3**, no Node.
3. Variables: `GH_REPO` (tu repo). `/list` debe mostrar los programas (hoy `HELLO.BIN`).
4. En el sistema: `make pc-basic-doom.img HUB_URL=https://tu-hub.onrender.com` o la tecla `U` en PKG.

Detalles y seguridad: `hub/README.md`.

## 8. HTTPS con Render (raiz cruzada)

Cadena de Render: hoja (P-256) <- WE1 (P-256) <- **GTS Root R4** (P-384), con firma cruzada de GlobalSign Root CA (RSA). iPXE solo reconoce raices por huella, y daba `Permission denied (0216eb3c)` ("No usable certificates").

`tools/net/x509-cross-signed-roots.patch` anade a `x509_validate_chain` un bloque que, para cada certificado de la cadena que no es raiz, busca en el almacen un certificado raiz de confianza con el mismo nombre y la misma llave publica, y lo sustituye. `tools/net/build.sh` aplica el parche (si no tiene la marca `BASICOS: cross-signed roots`) y embebe las raices de `/etc/ssl/certs/ca-certificates.crt`. Tambien incluye hora por RTC y entropia de respaldo (jitter del TSC).

## 9. Compilacion con GCC nuevo

- `-std=gnu17` en `CFLAGS` (el defecto C23 rompe el codigo).
- `incompatible-pointer-types` es error: casts explicitos para `map_mmio` y `blk_api` en la kapi.
- Falta de `nasm`: `sudo pacman -S nasm`.
- "El kernel no cabe": subir `KSECT` (ahora 224).

## 10. Pruebas hechas

- QEMU: INSTALL en disco vacio y sobre el mismo disco (subcarpetas, nombres largos; sha256 de todos los archivos iguales), arranque desde el disco instalado.
- QEMU: PKG guardar, ejecutar sin red, borrar; prueba de estres del escritor FAT16.
- TLS con una cadena igual a la de Render; PKG contra Render real funciona.

## 11. Pendiente

- Probar INSTALL en un USB real (BIOS/legacy).
- Escritura en USB nativo (EHCI).
- Opcionales: suavizado/scanlines en Doom, reproductor de video (`PLAY.APP`), volumen separado musica/efectos, prueba con DOOM2.WAD.

- **KAPI v13 / .BIN reubicables:** los programas de la tienda cargan en RAM dinámica (`K->binload`, `binload.c`, `tools/mkreloc`); se pueden abrir varios a la vez y cerrar liberando sus bancos.
- **Pantalla de arranque nueva:** la B de BASIC-OS ondeando como bandera sobre fondo negro, con los creditos y mensajes que rotan. Dura al menos 3.6 s y una tecla la salta (`vga_splash_wait` en `kernel.c`, mensajes en la tabla `spl_msgs` de `vga.c`). El logo vive en `docs/logo.png` y, comprimido, en `splash_logo.h`.

## JavaScript: DUK y QJS, bos-gcc y bosrun

- `tools/bos-gcc`: compila un `.c` con `main()` normal a un `.BIN` reubicable, desde Linux.
- `DUK.BIN` (Duktape) y `QJS.BIN` (QuickJS) como programas de la tienda; `tools/js/build.sh` los construye. Ver `docs/JS.md`.
- `tools/bosrun`: corre un `.BIN` en Linux para probar rapido.
- La libc gana `setjmp.h`, `localtime_r`, `malloc_usable_size`, `alloca`, mas funciones de `math.h` y `lrint`.

## NetSurf con JavaScript y descargas

- NetSurf corre scripts con Duktape + nsgenbind (`<script>`, DOM, `innerHTML`...).
- Descargas: `/get/X.BIN` del hub a `/APPS`, `.BVC` a `/VIDEOS` y se reproduce con PLAY, el resto a `/DOWNLOADS`. Ver `docs/JS.md`.
