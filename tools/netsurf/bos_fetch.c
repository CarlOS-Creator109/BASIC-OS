/* bos_fetch.c - fetcher http:// y https:// de NetSurf para BASIC-OS: pide cada URL a BN ("@bnm raw", ver
 * tools/bn/bnraw.h). La peticion bloquea mientras baja (BN aun no es asincrono). La IP del DHCP se guarda para no
 * repetir el DHCP en cada imagen u hoja de estilo. POST de formularios: solo urlencoded. */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <bos.h>
#include <libwapcaplet/libwapcaplet.h>

#include "utils/nsurl.h"
#include "utils/ring.h"
#include "utils/log.h"
#include "netsurf/inttypes.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "bnraw.h"

#define RESP_MAX (24u << 20)              /* lo mismo que admite BN (HTTPMAX) */

struct bos_ctx {
    struct fetch *parent;
    nsurl *url;
    char *post;                           /* cuerpo urlencoded, o 0 */
    bool multipart, aborted, locked;
    struct bos_ctx *r_next, *r_prev;
};

void bos_note(const char *s);               /* bos_surface.c: aviso en la barra de titulo de la ventana */
void bos_prog(int on, int sube, unsigned done, unsigned total, const char *que);   /* bos_surface.c: la barra */

/* El callback de avance lo llama BN, que es otro modulo: compilado sin SSE y con CR4.OSFXSR apagado. Antes de
 * tocar un registro xmm (memcpy, snprintf) hay que volver a prenderlo, igual que hace COSMOS en cm_prog. */
static inline __attribute__((always_inline)) void sse_on(void)
{
    unsigned long c;
    unsigned mx = 0x1F80;
    __asm__ volatile("mov %%cr0, %0" : "=r"(c));
    c &= ~((1ul << 2) | (1ul << 3));
    c |= 1ul << 1;
    __asm__ volatile("mov %0, %%cr0" : : "r"(c) : "memory");
    __asm__ volatile("mov %%cr4, %0" : "=r"(c));
    c |= (1ul << 9) | (1ul << 10);
    __asm__ volatile("mov %0, %%cr4" : : "r"(c) : "memory");
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

static char cur_name[32];                   /* el archivo de la peticion en curso, para el aviso */
static struct bos_ctx *ring;
static unsigned int dhcp_ip, dhcp_mask, dhcp_gw, dhcp_dns;
static unsigned char gw_mac[6], gw_mac_ok;
static unsigned long long nicbank;          /* la tarjeta que BN deja andando entre peticiones */

/* El nombre del archivo que se esta pidiendo, sacado de la URL: lo que va tras la ultima '/' y antes de
 * '?' o '#'. Si la URL acaba en '/' (una pagina), se queda el host. Es lo que se lee en el aviso. */
static void nombre_de(const char *url, char *o, int max)
{
    const char *p = url, *ini, *host;
    int k = 0;
    if (!strncasecmp(p, "http://", 7)) p += 7;
    else if (!strncasecmp(p, "https://", 8)) p += 8;
    host = p;
    ini = p;
    for (; *p && *p != '?' && *p != '#'; p++)
        if (*p == '/') ini = p + 1;
    if (!*ini || *ini == '?' || *ini == '#') {        /* no hay archivo: me quedo con el host */
        for (ini = host; *ini && *ini != '/' && *ini != '?' && k + 1 < max; ini++) o[k++] = *ini;
        o[k] = 0;
        return;
    }
    for (; *ini && *ini != '?' && *ini != '#' && k + 1 < max; ini++) o[k++] = *ini;
    o[k] = 0;
}

/* Avance de la peticion. BN lo llama unas seis veces por segundo mientras sube o baja (ver bnraw_prog en
 * tools/bn/bnraw.h). Va a dos sitios: al titulo de la ventana (lo pinta el escritorio, que no se para) y a
 * la barra grafica de bos_prog, que es la que se ve tambien a pantalla completa. Devuelve 0: cortar con ESC
 * ya lo hace BN en sus propios lazos. */
static int ns_prog(void *user, int phase, unsigned done, unsigned total, int last)
{
    char m[88];
    int sube = (phase == BNRAW_SUBE);
    sse_on();
    (void)user; (void)last;
    if (total)
        snprintf(m, sizeof m, "NETSURF - %s %s: %u de %u KB (%u%%)", sube ? "subiendo" : "bajando", cur_name,
                 done >> 10, total >> 10, (unsigned)((unsigned long long)done * 100 / total));
    else
        snprintf(m, sizeof m, "NETSURF - %s %s: %u KB...", sube ? "subiendo" : "bajando", cur_name, done >> 10);
    bos_note(m);
    bos_prog(1, sube, done, total, cur_name);
    return 0;
}

static void send_cb(struct bos_ctx *c, const fetch_msg *m)
{
    c->locked = true;
    fetch_send_callback(m, c->parent);
    c->locked = false;
}

static void send_error(struct bos_ctx *c, const char *e)
{
    fetch_msg m;
    m.type = FETCH_ERROR;
    m.data.error = e;
    send_cb(c, &m);
}

static bool bos_init(lwc_string *scheme) { (void)scheme; return true; }
/* al salir de NetSurf: que BN apague la tarjeta y devuelva su banco (si no, seguiria escribiendo por DMA) */
static void bos_fini(lwc_string *scheme)
{
    const struct kapi *K = libc_kapi();
    struct bnraw r;
    (void)scheme;
    if (!nicbank) return;
    memset(&r, 0, sizeof r);
    r.magic = BNRAW_MAGIC;
    r.size = sizeof r;
    r.nicbank = nicbank;
    snprintf((char *)K->args, 150, "@bnm raw-close 0x%lx", (unsigned long)&r);
    K->exec("BN.APP");
    nicbank = 0; dhcp_ip = 0; gw_mac_ok = 0;
}
/* la ventana se cerro con NetSurf a medias (su tarea ya no corre): lo mismo que al salir */
void bos_fetch_close(void) { bos_fini(0); }
static bool bos_can_fetch(const nsurl *url) { (void)url; return true; }

static void *bos_setup(struct fetch *parent, nsurl *url, bool only_2xx, bool downgrade_tls, const char *post_urlenc,
                       const struct fetch_multipart_data *post_multipart, const char **headers)
{
    struct bos_ctx *c = calloc(1, sizeof *c);
    (void)only_2xx; (void)downgrade_tls; (void)headers;
    if (!c) return NULL;
    c->parent = parent;
    c->url = nsurl_ref(url);
    if (post_urlenc) c->post = strdup(post_urlenc);
    c->multipart = post_multipart != NULL;
    RING_INSERT(ring, c);
    return c;
}

static bool bos_start(void *ctx) { (void)ctx; return true; }
static void bos_abort(void *ctx) { ((struct bos_ctx *)ctx)->aborted = true; }

static void bos_free(void *ctx)
{
    struct bos_ctx *c = ctx;
    nsurl_unref(c->url);
    free(c->post);
    free(c);
}

/* una peticion completa; true si la fetch sigue viva (no se aborto en un callback) */
static void bos_do(struct bos_ctx *c)
{
    const struct kapi *K = libc_kapi();
    struct bnraw r;
    char *buf, *p, *end, *location = NULL;
    fetch_msg m;
    int exec;
    unsigned t_exec;

    if (c->multipart) { send_error(c, "BASIC-OS: formularios con archivos (multipart) aun no"); return; }
    buf = malloc(RESP_MAX);
    if (!buf) { send_error(c, "BASIC-OS: sin memoria para la respuesta"); return; }

    memset(&r, 0, sizeof r);
    r.magic = BNRAW_MAGIC;
    r.size = sizeof r;
    r.method = (unsigned long)(c->post ? "POST" : "GET");
    r.url = (unsigned long)nsurl_access(c->url);
    if (c->post) {
        r.body = (unsigned long)c->post;
        r.bodylen = (unsigned)strlen(c->post);
        r.ctype = (unsigned long)"application/x-www-form-urlencoded";
    }
    r.buf = (unsigned long)buf;
    r.cap = RESP_MAX - 1;
    r.ip = dhcp_ip; r.mask = dhcp_mask; r.gw = dhcp_gw; r.dns = dhcp_dns;
    memcpy(r.gwmac, gw_mac, 6); r.gwmac_ok = gw_mac_ok;
    r.nicbank = nicbank;

    r.prog = (unsigned long)ns_prog;              /* que BN cuente el avance: la peticion bloquea esta tarea */
    nombre_de(nsurl_access(c->url), cur_name, sizeof cur_name);

    snprintf((char *)K->args, 150, "@bnm raw 0x%lx", (unsigned long)&r);
    t_exec = K->ms();
    exec = K->exec("BN.APP");
    bos_prog(0, 0, 0, 0, 0);                      /* quita la barra y devuelve lo que habia debajo */
    bos_note("");                                 /* ya acabo: el titulo vuelve a lo suyo */
    if (r.ip) { dhcp_ip = r.ip; dhcp_mask = r.mask; dhcp_gw = r.gw; dhcp_dns = r.dns; }
    gw_mac_ok = r.gwmac_ok;
    if (r.gwmac_ok) memcpy(gw_mac, r.gwmac, 6);
    nicbank = r.nicbank;
    NSLOG(netsurf, INFO, "BN %s -> exec %d err %d status %d len %u (ms: exec %u, tarjeta %u, http %u, total BN %u)",
          nsurl_access(c->url), exec, r.err, r.status, r.len, K->ms() - t_exec, r.ms_nic, r.ms_http, r.ms_total);

    if (exec < 0 || (r.err != BNRAW_OK && r.err != BNRAW_SMALL) || r.len == 0) {
        dhcp_ip = 0; gw_mac_ok = 0;                    /* que la siguiente vuelva a hacer DHCP y ARP */
        free(buf);
        send_error(c, r.err == BNRAW_NONIC ? "BN: no hay tarjeta de red e1000" :
                      r.err == BNRAW_NODHCP ? "BN: sin DHCP (cable o red?)" :
                      r.err == BNRAW_CERT ? "El certificado del servidor no es de fiar" : "BN: no se pudo bajar la pagina");
        return;
    }
    buf[r.len] = 0;
    fetch_set_http_code(c->parent, r.status);

    /* cabeceras: una por linea, sin la de estado. Content-Length/Transfer-Encoding los ponemos nosotros (BN ya
     * quito el "chunked"). */
    p = strstr(buf, "\r\n");
    end = buf + (r.hdrlen >= 2 ? r.hdrlen - 2 : 0);
    while (p && p < end && !c->aborted) {
        char *line = p + 2, *nl = strstr(line, "\r\n");
        size_t n;
        if (!nl || nl > end) nl = end;
        n = (size_t)(nl - line);
        if (n && strncasecmp(line, "Transfer-Encoding:", 18) && strncasecmp(line, "Content-Length:", 15)) {
            if (!strncasecmp(line, "Location:", 9)) {
                char *v = line + 9;
                while (*v == ' ') v++;
                free(location);
                location = strndup(v, (size_t)(nl - v));
            }
            m.type = FETCH_HEADER;
            m.data.header_or_data.buf = (const uint8_t *)line;
            m.data.header_or_data.len = n;
            send_cb(c, &m);
        }
        p = nl < end ? nl : NULL;
    }
    if (!c->aborted) {
        char cl[48];
        int n = snprintf(cl, sizeof cl, "Content-Length: %u", r.len - r.hdrlen);
        m.type = FETCH_HEADER;
        m.data.header_or_data.buf = (const uint8_t *)cl;
        m.data.header_or_data.len = (size_t)n;
        send_cb(c, &m);
    }

    if (!c->aborted && r.status >= 300 && r.status < 400 && location) {
        m.type = FETCH_REDIRECT;
        m.data.redirect = location;
        send_cb(c, &m);
    } else if (!c->aborted) {
        if (r.len > r.hdrlen) {
            m.type = FETCH_DATA;
            m.data.header_or_data.buf = (const uint8_t *)buf + r.hdrlen;
            m.data.header_or_data.len = r.len - r.hdrlen;
            send_cb(c, &m);
        }
        if (!c->aborted) {
            m.type = FETCH_FINISHED;
            send_cb(c, &m);
        }
    }
    free(location);
    free(buf);
}

static void bos_poll(lwc_string *scheme)
{
    struct bos_ctx *c, *keep = NULL;
    (void)scheme;
    while (ring) {
        c = ring;
        RING_REMOVE(ring, c);
        if (c->locked) { RING_INSERT(keep, c); continue; }
        if (!c->aborted) bos_do(c);
        fetch_remove_from_queues(c->parent);
        fetch_free(c->parent);
    }
    ring = keep;
}

nserror fetch_bos_register(void)
{
    static const char *const schemes[] = { "http", "https" };
    const struct fetcher_operation_table ops = {
        .initialise = bos_init, .acceptable = bos_can_fetch, .setup = bos_setup, .start = bos_start,
        .abort = bos_abort, .free = bos_free, .poll = bos_poll, .finalise = bos_fini
    };
    unsigned i;
    for (i = 0; i < 2; i++) {
        lwc_string *s;
        nserror e;
        if (lwc_intern_string(schemes[i], strlen(schemes[i]), &s) != lwc_error_ok) return NSERROR_NOMEM;
        e = fetcher_add(s, &ops);
        if (e != NSERROR_OK) return e;
    }
    return NSERROR_OK;
}
