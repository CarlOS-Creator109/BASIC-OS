/* tienda.h - el candado de la zona fija 0x9000000-0xB000000 ("TIENDA"), kapi 18 (ver ram.c, RAM_TIENDA)
 *
 * Los .BIN de los de antes (sin tabla de reubicacion), PKG mientras baja, FORO al enviar, PLAY con MEM: y SAY usan esa
 * zona fija. Antes cada uno miraba solo el aviso de binwin.h (un programa con ventana) y podian pisarse: PKG bajando
 * encima de un juego de bas2bin, un .BIN de los de antes encima de PKG... Ahora el kernel lleva quien la tiene:
 * se toma antes de tocarla y se suelta al terminar. Si la tiene otro, NO se usa y se avisa con su nombre.
 * Con un kernel viejo (kapi < 18) no hay candado y todo sigue como antes.
 */
#ifndef TIENDA_H
#define TIENDA_H
#include "kapi.h"

/* 1 = la zona es de who (o el kernel es viejo y no lleva la cuenta), 0 = la tiene otro */
static inline int tienda_take(const struct kapi *k, const char *who)
{
    if (k->ver < 18 || !k->ram) return 1;
    return k->ram(RAM_TIENDA, 0, TND_TAKE, who) != 0;
}
static inline void tienda_free(const struct kapi *k, const char *who)
{
    if (k->ver >= 18 && k->ram) k->ram(RAM_TIENDA, 0, TND_FREE, who);
}
/* pasa la zona de de a who (PKG abre la ventana de un .BIN de los de antes y se va: la zona sigue siendo de ese .BIN) */
static inline void tienda_give(const struct kapi *k, const char *de, const char *who)
{
    if (k->ver >= 18 && k->ram) k->ram(RAM_TIENDA, (unsigned long long)(unsigned long)de, TND_GIVE, who);
}
/* quien la tiene ("" si esta libre o el kernel es viejo) */
static inline const char *tienda_owner(const struct kapi *k)
{
    unsigned long long p;
    if (k->ver < 18 || !k->ram) return "";
    p = k->ram(RAM_TIENDA, 0, TND_OWNER, 0);
    return p ? (const char *)(unsigned long)p : "";
}
#endif
