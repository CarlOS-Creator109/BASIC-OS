/* bos.h - el arranque de la libc de BASIC-OS (lo que en Unix seria crt0).
 *
 * Con esto un programa portado se escribe con un main() normal:
 *
 *   #include <stdio.h>
 *   #include <bos.h>
 *   int main(int argc, char **argv) { printf("hola, %s\n", argc > 1 ? argv[1] : "mundo"); return 0; }
 *   BOS_MAIN(main)                     // genera el mod_main que arranca la libc y llama a main
 *
 * argv sale de lo que el usuario escribio tras el comando (K->args), partido por espacios.
 * exit() vuelve aqui desde cualquier profundidad; al salir se corren los atexit, se cierran los
 * FILE abiertos y se devuelve toda la memoria de malloc al asignador del sistema.
 */
#ifndef _BOS_BOS_H
#define _BOS_BOS_H
#include "kapi.h"

int  libc_start(const struct kapi *k, int (*main_fn)(int, char **));
void libc_init(const struct kapi *k);    /* si prefieres no usar main(): llamalo al empezar...  */
void libc_fini(void);                     /* ...y esto al terminar */
void libc_boot(const struct kapi *k);     /* libc_start en partes (programa que deja una ventana y sigue en otra tarea): */
int  libc_call_main(int (*main_fn)(int, char **), int argc, char **argv);   /* argv = 0: los de K->args */
/* archivos de solo lectura dentro del programa: se buscan antes que el disco ("/NETSURF/Messages" o "HD0.1:/NETSURF/...") */
struct libc_mfile { const char *path; const void *data; unsigned long len; };
void libc_memfs(const struct libc_mfile *t, int n);
const struct kapi *libc_kapi(void);       /* el kapi, por si el programa lo necesita directo */
void libc_set_root(const char *dev);      /* rutas "/X" = dev + "/X" (por defecto "HD0.1:") */
const char *libc_root(void);
void libc_console(int on);                /* 0: printf/stderr no pintan en la pantalla (modo grafico propio)... */
const char *libc_captured(unsigned long *len);   /* ...y lo que se escribio mientras tanto queda aqui */

#define BOS_MAIN(fn) int mod_main(const struct kapi *k) { return libc_start(k, fn); }

#endif
