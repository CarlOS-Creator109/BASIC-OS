/* ia.c - IA.APP: pregunta a una IA que corre en TU servidor (por ejemplo ollama en una Dell) por HTTP/HTTPS.
 *
 * Flujo:  IA.APP -> arma el cuerpo en APP_BASE ("BOSIA 1\nCLAVE\npregunta") -> BNM ("@bnm post URL/ask": BN primero, iPXE de
 *         reserva) -> el servidor (tools/ia/ia_server.py) se la pasa a ollama -> la respuesta (texto ASCII) llega a LIST_ADDR.
 * Direccion y clave: IA.CFG en la particion FAT (1a linea = URL del servidor, por ejemplo https://mi-dell.ts.net o
 *         http://192.168.1.87:8088; 2a linea = clave, opcional). Sin IA.CFG se pregunta la URL.
 * Uso:  IA   (o EXEC "IA.APP")     escribe tu pregunta y Enter. /URL = cambiar el servidor, /SALIR o ESC = salir.
 * La consola solo pinta ASCII (el servidor quita acentos) y entrega MAYUSCULAS: sin Shift sale minuscula.
 */
#include "kapi.h"
#include "mod_head.h"
#include "sys/binwin.h"
#include "sys/tienda.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define APP_BASE   0x9000000u
#define LIST_ADDR  0xB000000u
#define LIST_MAX   0x100000u
#define MBOX_ADDR  0xB100000u
#define MBOX_MAGIC 0x48545342u          /* 'BSTH' */

struct mbox { u32 magic, app_len, list_len, spare; };
struct bootinfo { u32 magic; u16 w, h, pitch; u8 bpp, gfx; u32 fb; u8 rs, rp, gs, gp, bs, bp; u16 e820n; u16 extkb; } __attribute__((packed));
struct e820 { u64 base, len; u32 type, attr; } __attribute__((packed));
#define BI ((const struct bootinfo *)0x6000)
#define E8 ((const struct e820 *)0x6020)

static const struct kapi *K;
static char url[96];
static char key[64];

static void pr(const char *s) { K->print(s); }

static u64 ram_end(void)
{
    u64 end = 0;
    int i;
    if (BI->e820n) {
        for (i = 0; i < BI->e820n; i++)
            if (E8[i].type == 1 && E8[i].base <= 0x4000000ull && E8[i].base + E8[i].len > 0x4000000ull)
                end = E8[i].base + E8[i].len;
    } else {
        end = ((u64)BI->extkb + 1024) * 1024;
    }
    return end;
}

static void load_cfg(void)
{
    static const char *const where[] = {
        "HD0.1:IA.CFG", "HD1.1:IA.CFG", "HD2.1:IA.CFG", "HD3.1:IA.CFG", "HD0:IA.CFG", "FD1:IA.CFG", "USB0.1:IA.CFG", 0
    };
    char buf[200];
    unsigned total = 0;
    int i, n;
    for (i = 0; where[i]; i++) {
        total = 0;
        n = K->read(where[i], buf, (int)sizeof buf - 1, &total);
        if (n > 8) {
            int j = 0, k = 0, q = 0;
            while (j < n && (buf[j] == ' ' || buf[j] == '\r' || buf[j] == '\n')) j++;
            while (j < n && buf[j] > ' ' && k < (int)sizeof url - 1) url[k++] = buf[j++];
            while (k > 0 && url[k - 1] == '/') k--;
            url[k] = 0;
            while (j < n && buf[j] != '\n') j++;
            while (j < n && (buf[j] == ' ' || buf[j] == '\r' || buf[j] == '\n')) j++;
            while (j < n && buf[j] > ' ' && q < (int)sizeof key - 1) key[q++] = buf[j++];
            key[q] = 0;
            if (k > 8) return;
        }
    }
    url[0] = 0;
}

/* una linea con eco; devuelve la longitud, -1 con ESC. Sin Shift sale minuscula (la consola entrega mayusculas). */
static int readline(char *buf, int max)
{
    int len = 0;
    for (;;) {
        int c = K->poll();
        if (!c) { K->sleep(5); continue; }
        if (c >= 'a' && c <= 'z') c -= 32;
        else if (c >= 'A' && c <= 'Z') c += 32;
        if (c == 27) return -1;
        if (c == '\r' || c == '\n') { pr("\n"); buf[len] = 0; return len; }
        if ((c == 8 || c == 127 || c == 20) && len) { len--; pr("\b \b"); continue; }
        if (c >= 32 && c < 127 && len < max - 1) {
            char s[2];
            buf[len++] = (char)c;
            s[0] = (char)c; s[1] = 0;
            pr(s);
        }
    }
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
    }
    return !*a && !*b;
}

static void ask_url(void)
{
    char buf[96];
    int n, k = 0;
    pr("Direccion del servidor de IA (https://... o http://192.168.1.87:8088; Enter = dejar la actual): ");
    n = readline(buf, sizeof buf);
    if (n <= 0) return;
    while (k < n && k < (int)sizeof url - 1) { url[k] = buf[k]; k++; }
    while (k > 0 && url[k - 1] == '/') k--;
    url[k] = 0;
}

/* manda la pregunta por BNM y deja la respuesta en LIST_ADDR; devuelve su largo (0 = fallo) */
static u32 ask_in(const char *q, int ql);
/* la pregunta se arma en la zona fija 0x9000000: se toma con el candado del kernel mientras dura */
static u32 ask(const char *q, int ql)
{
    u32 r;
    if (!tienda_take(K, "IA")) {
        pr("IA: la memoria donde se arma el envio la usa "); pr(tienda_owner(K)); pr(": cierralo primero.\n");
        return 0;
    }
    r = ask_in(q, ql);
    tienda_free(K, "IA");
    return r;
}
static u32 ask_in(const char *q, int ql)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    u8 *out = (u8 *)(unsigned long)APP_BASE;
    char *args = (char *)K->args;
    const char *head = "BOSIA 1\n", *tail = "/ask", *cmd = "@bnm post ";
    int hl = 0, i = 0, j;
    {   const char *b = binwin_busy(ram_end());
        if (b) { pr("IA: cierra primero la ventana de "); pr(b); pr(" (usa la memoria donde se arma el envio).\n"); return 0; } }
    for (j = 0; head[j]; j++) out[hl++] = (u8)head[j];
    for (j = 0; key[j]; j++) out[hl++] = (u8)key[j];
    out[hl++] = '\n';
    for (j = 0; j < ql; j++) out[hl++] = (u8)q[j];
    m->magic = 0; m->app_len = 0; m->list_len = 0; m->spare = (u32)hl;
    for (j = 0; cmd[j]; j++) args[i++] = cmd[j];
    for (j = 0; url[j] && i < 150; j++) args[i++] = url[j];
    for (j = 0; tail[j]; j++) args[i++] = tail[j];
    args[i] = 0;
    K->exec("BN.APP");
    if (m->magic != MBOX_MAGIC || m->list_len == 0 || m->list_len >= LIST_MAX) return 0;
    ((char *)(unsigned long)LIST_ADDR)[m->list_len] = 0;
    return m->list_len;
}

int mod_main(const struct kapi *k)
{
    char q[300];
    K = k;
    load_cfg();
    pr("IA: pregunta a tu servidor de IA (ollama). /URL cambia el servidor, /SALIR o ESC sale.\n");
    if (!url[0]) ask_url();
    if (!url[0]) { pr("IA: sin direccion de servidor.\n"); return 1; }
    pr("Servidor: "); pr(url); pr("\n");
    for (;;) {
        int n;
        u32 r, j, s = 0;
        const char *t;
        pr("\nTU> ");
        n = readline(q, sizeof q);
        if (n < 0) break;
        if (!n) continue;
        if (ieq(q, "/salir")) break;
        if (ieq(q, "/url")) { ask_url(); continue; }
        pr("(pensando ... en una Dell con CPU puede tardar un rato)\n");
        r = ask(q, n);
        if (!r) { pr("\nIA: sin respuesta (servidor apagado, clave equivocada o sin red).\n"); continue; }
        t = (const char *)(unsigned long)LIST_ADDR;
        while (s < r && (t[s] == ' ' || t[s] == '\n' || t[s] == '\r')) s++;   /* el servidor manda espacios de aviso al inicio */
        pr("\nIA> ");
        for (j = s; j < r; j++) {
            char c[2];
            c[0] = t[j] == '\r' ? 0 : t[j];
            c[1] = 0;
            if (c[0]) pr(c);
        }
        pr("\n");
    }
    return 0;
}
