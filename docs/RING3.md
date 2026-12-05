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

## Limites que quedan

* Sin pipes (`|`), redireccion (`>`), `dup2` ni senales de verdad (kill termina el proceso, no hay manejadores).
* `fork` copia la memoria entera (sin copy-on-write) y cada proceso ocupa un banco de 32 MB: con 512 MB de RAM caben
  unos 10 procesos a la vez. Con 256 MB no alcanza (usa `-m 512` o mas).
* Los descriptores de archivo de `fd.c` son 8 para todo el sistema (compartidos entre padre e hijo como en Unix).
* Mientras hay procesos de ring 3, la terminal que los lanzo espera (RUN3 vuelve cuando terminan todos).
* NetSurf, COSMOS, MPLAY y los .BIN de la tienda siguen en ring 0.
