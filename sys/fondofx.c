/* fondofx.c - FONDOFX.ELF: los fondos animados del escritorio (B 3D, MAR, COMPUTADORA) en un ELF aparte.
 *
 * GUI.SYS es un modulo del kernel y se compila como el kernel: -Os y sin registros SSE. Este ELF se compila con
 * gcc normal, -O2 y SSE2, y el escritorio lo carga (si esta en /SYS y el sistema es de 64 bits) y lo llama en
 * paralelo por franjas con K->cpu(CPU_RUN): cada nucleo pinta una parte de la pantalla. El codigo de dibujo es
 * el mismo de siempre (gui_fx.h); si no esta este ELF, GUI.SYS usa su copia integrada.
 *
 * Las franjas corren en los nucleos ayudantes: aqui no se llama a K para nada mientras se dibuja.
 * Lo que se pinta con SSE queda a salvo: el reloj guarda los registros SSE al cambiar de tarea (irq.c).
 */
#include "ui.h"

static u8 *desk;
static int SW, SH, NITEMS;
static const struct icon *icons;

void *memcpy(void *d, const void *s, unsigned long n)
{
    u8 *a = d;
    const u8 *b = s;
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, unsigned long n)
{
    u8 *a = d;
    while (n--) *a++ = (u8)c;
    return d;
}

static int isin(int a)                   /* seno de 256 pasos por vuelta, -127..127 (igual que gui.c) */
{
    int s;
    a &= 255;
    if (a < 128) {
        s = a * (128 - a);
        return s * 127 / 4096;
    }
    a -= 128;
    s = a * (128 - a);
    return -(s * 127 / 4096);
}

#include "gui_fx.h"

const struct fx_plug *fx_main(const struct fx_host *h)
{
    if (!h || h->ver != FX_PLUG_VER)
        return 0;
    K = h->K;
    desk = h->desk;
    SW = h->sw;
    SH = h->sh;
    icons = h->icons;
    NITEMS = h->nicons;
    return &fx_builtin;
}
