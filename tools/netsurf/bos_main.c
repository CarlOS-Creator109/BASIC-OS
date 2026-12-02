/* bos_main.c - arranque de NetSurf en BASIC-OS (NETSURF.BIN).
 *   RUNBIN "HD0.1:/NETSURF.BIN"                         abre la pagina de bienvenida
 *   RUNBIN "HD0.1:/NETSURF.BIN","file:///NETSURF/x.html" abre esa direccion
 * Los recursos (Messages, default.css...) van en HD0.1:/NETSURF/. F10 o Ctrl+Q para salir. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <bos.h>
#include "mod_head.h"

int  ns_main(int argc, char **argv);            /* main() de frontends/framebuffer/gui.c, renombrado */
void bos_surface_register(const struct kapi *k);

struct bootinfo_wh { unsigned magic; unsigned short w, h; } __attribute__((packed));

static int bos_netsurf(int argc, char **argv)
{
    static char w[12], h[12];
    char *av[12];
    int n = 0;
    const struct bootinfo_wh *bi = (const void *)0x6000;
    bos_surface_register(libc_kapi());
    snprintf(w, sizeof w, "%d", bi->w);
    snprintf(h, sizeof h, "%d", bi->h);
    av[n++] = "netsurf";
    if (argc > 2 && !strcasecmp(argv[2], "-v")) av[n++] = "-v";   /* registro detallado -> /NETSURF/LOG.TXT */
    av[n++] = "-f"; av[n++] = "bos";
    av[n++] = "-w"; av[n++] = w;
    av[n++] = "-h"; av[n++] = h;
    av[n++] = "-b"; av[n++] = "32";
    av[n++] = argc > 1 ? argv[1] : "file:///NETSURF/welcome.html";
    av[n] = 0;
    return ns_main(n, av);
}

BOS_MAIN(bos_netsurf)
