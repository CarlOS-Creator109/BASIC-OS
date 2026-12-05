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

## Limites de esta primera fase

* **Un proceso de ring 3 a la vez**, lanzado desde la consola (`RUN3`); no desde el escritorio todavia.
* Sin `fork`/`exec`/`wait`/pipes ni planificador de procesos: es lo siguiente (cada proceso con su pila del kernel
  y cambio de contexto desde el reloj).
* Mientras corre, el resto del sistema espera; las teclas que lleguen mientras calcula se pierden (solo ESC se mira).
* Necesita al menos dos bancos de 32 MB libres (con 256 MB de RAM solo hay uno libre: usa `-m 512` o mas).
* Los programas de la tienda (.BIN, NetSurf, COSMOS...) siguen en ring 0.
