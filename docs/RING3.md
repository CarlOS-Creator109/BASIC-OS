# Ring 3 y NPA: el primer paso para ser Unix-like

Hasta ahora todo corria en ring 0 con identidad total: un programa con un bug tumbaba el sistema. Ahora un programa
ELF64 puede correr en **ring 3**, con su propio espacio de direcciones, y si hace algo prohibido muere **el programa**,
no BASIC-OS.

## NPA (Numero de Proceso Activo = el PID)

| NPA | Quien |
|---|---|
| 1 | KERNEL |
| 2 | BASIC (la consola) |
| 3 | ESCRITORIO (APAGADO si no esta abierto) |
| 4 en adelante | cada programa de ring 3 (`getpid()` devuelve su NPA; `getppid()` = 2) |

El comando `NPA` los lista (los programas que terminaron salen con su codigo). Los NPA no se reusan en un arranque.

## Usar

```
tools/bos-user user/hola.c -o HOLA.ELF         (en Linux; hace falta make libc no: solo gcc y ld)
RUN3 "HD0.1:/BIN/HOLA.ELF","uno 'dos tres'"   (en BASIC; argumentos con espacios entre '...' porque en BASIC no se puede escapar ")
NPA
```
Las imagenes (`make super`) traen `/BIN` con los ejemplos de `user/`: HOLA, CAT, ECO, CRASH (escribe en memoria del
kernel y muere con FALLO DE SEGMENTACION), DIV0 (ERROR ARITMETICO), SPIN (bucle infinito: ESC lo detiene).

## Como funciona (user.c)

* **Memoria**: cada proceso tiene su PML4. La primera entrada (kernel, RAM y framebuffer) es compartida y solo de
  supervisor; el programa vive en la segunda (`0x80_0000_0000` en adelante), que solo existe en su espacio. Un banco de
  32 MB por proceso (pila del kernel de 128 KB + tablas + paginas). Al terminar el banco se devuelve.
* **ELF**: ET_DYN (PIE, el que genera `bos-user`) se carga en `0x80_0040_0000` con sus reubicaciones RELATIVE; ET_EXEC
  si su direccion cae en la zona de usuario. Pila de 256 KB con argc/argv/envp/auxv como Linux.
* **Syscalls**: instruccion `SYSCALL` con los **numeros y registros de Linux x86-64**: read, write, open, close,
  lseek, mmap (anonimo), munmap, brk, writev, nanosleep, getpid, getppid, exit, exit_group, clock_gettime, arch_prctl,
  getcwd, ioctl (-ENOTTY)... el resto devuelve -ENOSYS. Los archivos usan la capa de `fd.c`.
* **Fallos**: una excepcion en ring 3 imprime `[NPA n] programa: FALLO DE SEGMENTACION RIP .. DIR ..` y el proceso
  termina con 139 (SIGSEGV), 136 (SIGFPE) o 132 (SIGILL). **ESC** mata un programa que no responde (130).
* La GDT ahora trae 0x18/0x20 (datos y codigo de usuario) y el TSS en 0x28; se recarga tras cada llamada a la BIOS.

## Fase 2: varios procesos, fork / exec / wait y la shell

* **Planificador**: el reloj le quita la CPU a un proceso de ring 3 cada 10 ms (o en cuanto llega una tecla) y vuelve
  al bucle del kernel (`user_run`), que atiende el teclado, el escritorio y el audio y elige el siguiente proceso
  (turno rotativo). Cada proceso guarda sus registros, su estado SSE/x87 (fxsave) y su FS.
* **Llamadas nuevas**: `fork` (copia todas sus paginas a un banco nuevo), `execve`, `wait4` (con WNOHANG),
  `kill`, `sched_yield`, `clone` (solo como fork) y la propia 400 (`npa_line`, para `PS`).
* **Esperas sin gastar CPU**: `read` de la consola, `nanosleep` y `wait4` dejan el proceso "esperando" y corren los
  demas. La linea del teclado la arma el kernel (eco y borrar) y se le entrega al primer proceso que la pidio.
  Ctrl+D al principio de la linea = fin de archivo.
* **Huerfanos**: si el padre termina, sus hijos pasan al NPA 1 (el kernel los recoge). Los que nadie espera quedan
  como ZOMBI hasta el `wait` del padre.
* **SH.ELF**, la shell de ring 3: `HOLA a b`, `TIC 4 500 &` (segundo plano), `PS`, `KILL n`, `EXIT`. Busca los
  programas en `HD0.1:/BIN/NOMBRE.ELF` (o una ruta con `:`). ESC mata a todos los procesos y vuelve a BASIC.
* Ejemplos nuevos: `FORKT` (3 hijos con fork que cuentan en paralelo, cada uno con su copia de las variables, y el
  padre los espera) y `TIC n ms`.
* **Escritorio**: `RUN3` funciona en una TERMINAL del escritorio (el escritorio sigue animado mientras corren), y en
  ARCHIVOS un `.ELF` se abre con doble clic (lo corre en la terminal con su NPA). `NPA` muestra la columna PADRE.

Probado en QEMU: SH -> FORKT, TIC en segundo plano, SPIN en segundo plano mientras la shell responde, KILL, CRASH
dentro de la shell (muere solo el, la shell sigue), todo tambien dentro de la terminal del escritorio.

## Fase 3: tubos, redireccion y Ctrl+C

* **Descriptores de verdad**: cada descriptor es la consola, un archivo (fd.c) o un extremo de un tubo, con cuenta de
  referencias (fork y dup2 los comparten como en Unix). 0, 1 y 2 empiezan en la consola.
* **Llamadas nuevas**: `pipe`/`pipe2` (8 tubos de 4 KB), `dup`, `dup2`/`dup3`. Leer un tubo vacio o escribir uno lleno
  deja el proceso en "ESPERA TUBO" y corren los demas; sin escritores, leer da fin de archivo; sin lectores, -EPIPE.
* **SH**: `ECHO hola | MAY | WC` (hasta 6 programas), `CAT < X.TXT`, `ECHO x > X.TXT`, `>>` para agregar, `CD`, y el
  prompt muestra la carpeta. Programas nuevos: `ECHO`, `WC`, `MAY` (a mayusculas); `CAT` sin archivos lee la entrada.
* **Teclado de terminal**: lo que escribes se ve y se guarda aunque el programa todavia no lea (escritura adelantada).
  **Ctrl+C** termina el programa en primer plano (todos menos la shell; termina con la senal 2); ESC sigue matando todo.

Probado en QEMU: `ECHO hola mundo | MAY`, `ECHO uno dos tres | MAY | WC`, `>` y `>>` a `/PRUEBA.TXT` en el BFS,
`CAT < /PRUEBA.TXT | MAY`, y Ctrl+C sobre `TIC 50 200`.

## Fase 4: programas de Linux (musl) y BusyBox

* El ring 3 ya corre **binarios estaticos de Linux compilados con musl** (static-pie) sin cambiarlos: la pila trae
  argv, **envp** (PATH=/BIN, HOME=/, TERM=linux...) y el **auxv completo** (AT_PHDR, AT_ENTRY, AT_RANDOM...).
* **Rutas de Unix**: `/BIN/X` = `HD0.1:/BIN/X` (la unidad del programa), relativas desde la carpeta actual, con `.` y
  `..`. `/proc/self/exe` es el propio programa. Si `/BIN/HOLA` no existe pero `/BIN/HOLA.ELF` si, se usa ese.
* **Llamadas nuevas**: stat/lstat/fstat/newfstatat, access, openat, getdents64 (carpetas), chdir/getcwd, mkdir,
  rmdir, unlink, rename, uname, fcntl, ioctl de terminal (TCGETS, TIOCGWINSZ: la consola es una tty), readlink,
  vfork, getrandom, pread64, getrlimit, gettimeofday/time/clock_gettime con la **hora real del CMOS**...
* **BusyBox 1.37** (tools/busybox/build.sh, 69 comandos: ash, ls, grep, sed, awk, find, sort, du, date, cal, bc, vi no):
  `RUN3 "HD0.1:/BIN/BUSYBOX.ELF","sh"`. En SH.ELF, lo que no esta en /BIN se corre con busybox.
* En la terminal de ring 3 el teclado escribe en **minusculas** (Shift o Bloq Mayus = mayusculas), como en Unix.
* Arreglado: la BIOS (thunk.asm) borraba la base de FS (la TLS de musl) en cada lectura de disco: se restaura al
  volver de cada syscall.

Probado en QEMU: `ls -l /BIN | head -5`, `seq 1 10 | sort -rn | head -3 | tr 0-9 a-j`, `echo uno > /a.txt`,
`cat /a.txt | grep o | sed s/o/0/g`, `find / -name *.TXT`, `du -s /BIN`, `date`, `cal`, bucles `for` de ash.

## Fase 5: la consola es una terminal de verdad

* **Secuencias ANSI** (lo que mandan vi, less, clear, ls --color): mover el cursor (`ESC[r;cH`, A/B/C/D/G/d), borrar
  (`ESC[J`, `ESC[2J`, `ESC[K`), colores e inverso (`ESC[...m`, pasados a la paleta de 16 colores), ocultar el cursor.
* **UTF-8**: los acentos y la n con tilde se ven con la fuente de la BIOS (CP437); lo que no tiene letra sale sin acento o `?`.
  Los bytes de control de PETSCII ya no se cuelan desde un programa de Linux.
* **termios**: `TCGETS/TCSETS` de verdad. Sin `ICANON` la consola va **tecla por tecla** y las flechas, Inicio, Fin,
  RePag, AvPag y Supr llegan como en Linux (`ESC[A`...). En ese modo ESC es una tecla del programa (vi); Ctrl+C sigue
  cortando si el programa deja `ISIG`.
* **poll / ppoll / select / pselect6** (esperan sin gastar CPU).
* BusyBox ahora trae **vi**, **less**, **clear** y la **edicion de linea de ash con historial** (flechas arriba/abajo).

Probado en QEMU: `vi /nota.txt` (i, escribir, ESC, `:wq`) y `cat /nota.txt` lo muestra; flecha arriba en ash repite
el comando anterior; SH.ELF y sus tubos siguen igual.

## Fase 6: usuarios, SUDO y PKG en ring 3

* Dos usuarios, como en Linux: **bos** (uid 1000, con el que empieza todo programa de ring 3; casa en /HOME/BOS) y
  **root** (uid 0). `/ETC/PASSWD` y `/ETC/GROUP` hacen que `ls -l`, `id` y `whoami` digan los nombres.
* **Permisos en el kernel**: solo root cambia los archivos de la raiz y todo `/BIN`, `/SYS`, `/APPS` y `/ETC` (crear,
  escribir, borrar, renombrar, mkdir, touch); bos escribe en /HOME, /TMP, /VIDEOS... Un usuario solo mata sus procesos.
  La clave de sudo (`/ETC/SUDO.PW`) ni se puede leer sin ser root. Leer lo demas es libre. `NPA` muestra la columna USER.
* **SUDO** ("Super Usuario Destinado Orientado"), como el de Linux, con su charla del administrador la primera vez:
  - en BASIC: `SUDO` (un BASIC de root en ring 3) o `SUDO "pkg install X"`
  - en ash: `sudo comando`, `sudo -s` (shell de root, prompt `#`), `sudo passwd` (cambia la clave)
  - la clave de fabrica es **bos**; 3 intentos; no se ve al escribirla.
* **BASIC3.ELF**: el mismo basic.c en ring 3 (pantalla por ANSI, teclado tecla por tecla, archivos por syscalls,
  SAVE/LOAD en /HOME/BOS/BASIC3.DSK). Si un programa BASIC hace algo prohibido muere ese BASIC, no el sistema.
* **pkg** (ring 3) con la red por una syscall nueva (402: el kernel le pide la URL a BN en modo silencioso):
  `pkg list` (libre), `sudo pkg install NOMBRE` (un ELF va a /BIN/NOMBRE.ELF y se corre por nombre; un .BIN de la
  tienda a /APPS; otra cosa a /HOME/BOS), `sudo pkg remove NOMBRE`. Sin sudo: "necesitas sudo". El hub es el de HUB.CFG.
* Arreglado de paso: archivos nuevos vacios (touch) no se creaban; musl escribia 0 bytes con fwrite (pedazo vacio en
  writev); `ls -l` ya muestra la fecha real.

Probado en QEMU: SUDO en BASIC (clave mala y buena, BASIC de root), `whoami`/`id`, `touch /BIN/X` denegado,
`sudo -s` y escribir en /BIN, `/ETC`, `/TMP`, `pkg list` y `sudo pkg install saludo` contra un hub local, y `saludo b`.

## Fase 7: sockets

`socket`, `bind`, `listen`, `accept`/`accept4`, `connect`, `socketpair`, `send`/`recv` (`sendto`, `recvfrom`,
`sendmsg`, `recvmsg`), `shutdown`, `getsockname`/`getpeername`, `setsockopt`/`getsockopt`; `read`, `write`, `close`,
`poll`/`select`, `fcntl(O_NONBLOCK)` y `fstat` los conocen. Prueba: `RUN3 "HD0.1:/BIN/SOCKT.ELF","10.0.2.2 8080 /"`.

* **AF_UNIX / SOCK_STREAM**: de verdad, entre procesos. Uno conectado son dos tubos (uno por direccion), asi que
  bloquean y despiertan como `pipe()`. Los nombres de `bind` no crean archivo: viven en una tabla del kernel; los
  "abstractos" de Linux (el primer byte en 0) tambien sirven. Hasta 16 sockets y 4 conexiones en cola por servidor.
* **AF_INET / SOCK_STREAM** (0007): una **conexión de verdad que se queda abierta**. `connect` conecta, `write` manda
  al momento (y espera el ACK), `read` devuelve lo que haya llegado (0 = el otro cerró; ECONNRESET si se cortó) y
  `poll`/`select` despiertan cuando llega algo. Sirve para chats, IRC, telnet sencillo, SMTP o cualquier protocolo que
  va y viene, además de HTTP. BN lleva **una a la vez**: su estado (números de secuencia, puertos, IP) se guarda en el
  banco donde la tarjeta sigue andando entre llamadas (métodos `TCP-ABRE`, `TCP-MANDA`, `TCP-LEE` y `TCP-CIERRA` del
  modo raw). Si ya hay una abierta, las demás van en el modo de antes, **pregunta-respuesta**: `write` junta la
  petición y el primer `read` la manda entera y recibe hasta que el servidor cierra. Sin TLS (para HTTPS, BN o COSMOS).
  Para probar: `RUN3 "HD0:/BIN/NC.ELF","HOST PUERTO"` (un netcat) o `RUN3 "HD0:/BIN/NC.ELF","-T HOST PUERTO"` (prueba
  contra un servidor de eco que saluda primero).
* **AF_INET / SOCK_DGRAM**: solo DNS. Lo que va al puerto 53 lo resuelve el kernel con BN (metodo `DNS` del modo
  raw) y la respuesta queda lista para `recvfrom`/`recvmsg`: `getaddrinfo` de musl y `nslookup` de BusyBox funcionan.
* **AF_INET6**: no hay (`EAFNOSUPPORT`); los programas pasan solos a IPv4.
* Mientras haya sockets de red abiertos, la tarjeta queda encendida y el DHCP guardado; con el ultimo se apaga.

## Limites que quedan

* `vi` y la edicion de ash usan la consola de texto; en ventanas del escritorio funcionan igual (es la misma consola).
* Sin manejadores de senales (kill y Ctrl+C terminan el proceso) ni grupos de procesos.
* `fork` copia la memoria entera (sin copy-on-write) y cada proceso ocupa un banco de 32 MB: con 512 MB de RAM caben
  unos 10 procesos a la vez. Con 256 MB no alcanza (usa `-m 512` o mas).
* Los descriptores de archivo de `fd.c` son 8 para todo el sistema (compartidos entre padre e hijo como en Unix).
* Mientras hay procesos de ring 3, la terminal que los lanzo espera (RUN3 vuelve cuando terminan todos).
* NetSurf, COSMOS, MPLAY y los .BIN de la tienda siguen en ring 0.
* Con varios nucleos (ver docs/NUCLEOS.md), todos los procesos de ring 3 corren en el nucleo 0, tambien en modo SMP.
  Al entrar a ring 3 el kernel suelta su candado grande (las tareas de los otros nucleos siguen) y lo vuelve a tomar
  en cada syscall; probado con BusyBox, `nslookup` y `wget` en modo SMP.
* La consola de BASIC escribe MAYUSCULAS sin Shift (con Shift o Bloq Mayus, minusculas). `BUSYBOX` baja cada palabra
  salvo las rutas (llevan `/` o `:`); en una URL baja el esquema y el servidor y deja la ruta como se escribio, asi
  que `BUSYBOX "wget http://ejemplo.com/"` funciona sin Shift. Una opcion en mayuscula va con Shift o entre comillas
  simples: `'-O'`.
