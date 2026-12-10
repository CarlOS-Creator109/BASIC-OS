/* bos_download.c - descargas de NetSurf en BASIC-OS (lo que el navegador no sabe mostrar: videos, programas, archivos).
 *
 *   .BVC            se guarda en HD0.1:/VIDEOS/ y se reproduce con PLAY a pantalla completa (como COSMOS con los
 *                   videos del hub: /videos/get/NOMBRE.BVC)
 *   .MP4 .MKV ...   se guardan en HD0.1:/VIDEOS/ para MPLAY
 *   .BIN (PCBM)     se guarda en HD0.1:/APPS/: sale con su icono en el escritorio (los /get/NOMBRE.BIN del hub)
 *   lo demas        HD0.1:/DOWNLOADS/
 * Si el disco es FAT (nombres 8.3) y el nombre largo no cabe, se acorta conservando la extension. El resultado
 * se ve en la barra de estado de la ventana. Maximo lo que admite BN (24 MB por peticion). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <bos.h>

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/download.h"
#include "netsurf/window.h"
#include "desktop/download.h"
#include "desktop/gui_internal.h"
#include "sys/binwin.h"

#define DL_MAX (32u << 20)
#define VIDEO_BANK 0x9000000ul               /* donde PLAY espera el video en modo MEM: (igual que COSMOS) */

struct gui_download_window {
    download_context *ctx;
    struct gui_window *parent;
    char *buf;
    size_t len, cap;
    char name[80];
};

int bos_win_mode;                            /* 1: NetSurf corre en una ventana del escritorio (lo pone bos_main) */

/* video .BVC pendiente de reproducir: lo toma bos_play_prepare desde el escritorio (donde se puede lanzar PLAY) */
static char *play_buf;
static size_t play_len;

void bos_note(const char *s);               /* bos_surface.c: aviso en la barra de titulo de la ventana */

static void status(struct gui_window *g, const char *fmt, const char *a, long n)
{
    char m[200];
    snprintf(m, sizeof m, fmt, a, n);
    if (g && guit && guit->window && guit->window->set_status)
        guit->window->set_status(g, m);
    bos_note(m);                             /* y en el titulo: ahi no lo tapa el estado del navegador */
}

/* deja en 'o' letras, numeros, . - _ (mayusculas): %XX y lo raro pasan a '_' */
static void clean_name(const char *s, char *o, size_t max)
{
    size_t k = 0;
    const char *slash = strrchr(s, '/');
    if (slash) s = slash + 1;
    for (; *s && *s != '?' && *s != '#' && k + 1 < max; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '%' && s[1] && s[2]) { s += 2; c = '_'; }
        if (c >= 'a' && c <= 'z') c -= 32;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')) c = '_';
        if (c == '_' && k && o[k - 1] == '_') continue;
        o[k++] = (char)c;
    }
    o[k] = 0;
    if (!k) strcpy(o, "DESCARGA");
}

static const char *ext_of(const char *n)
{
    const char *d = strrchr(n, '.');
    return d ? d + 1 : "";
}

static int in_list(const char *e, const char *const *l)
{
    for (; *l; l++) if (!strcasecmp(e, *l)) return 1;
    return 0;
}

static const char *const media_ext[] = { "MP4", "M4V", "MKV", "WEBM", "AVI", "MOV", "OGG", "OGV", "FLV", "TS", "MPG", "MPEG",
                                         "MP3", "WAV", "FLAC", "M4A", "AAC", "OPUS", "WMV", 0 };

/* 8.3: NOMBRE.EXT con 8 letras como mucho */
static void short_name(const char *n, char *o)
{
    const char *d = strrchr(n, '.');
    size_t stem = d ? (size_t)(d - n) : strlen(n), i, k = 0;
    for (i = 0; i < stem && k < 8; i++) if (n[i] != '.') o[k++] = n[i];
    if (d) {
        o[k++] = '.';
        for (i = 1; d[i] && i <= 3; i++) o[k++] = d[i];
    }
    o[k] = 0;
}

static int write_file(const char *path, const char *buf, size_t len)
{
    FILE *f = fopen(path, "wb");
    size_t w;
    if (!f) return -1;
    w = fwrite(buf, 1, len, f);
    fclose(f);
    return w == len ? 0 : -2;
}

/* guarda en HD0.1:/dir/nombre (probando nombre largo, nombre corto y la raiz); deja la ruta en where */
static int save_file(const char *dir, const char *name, const char *buf, size_t len, char *where, size_t wmax)
{
    char sn[16], path[160];
    int r;
    mkdir("HD0.1:/APPS", 0);
    mkdir("HD0.1:/VIDEOS", 0);
    mkdir("HD0.1:/DOWNLOADS", 0);
    snprintf(path, sizeof path, "HD0.1:/%s/%s", dir, name);
    r = write_file(path, buf, len);
    if (r) {
        short_name(name, sn);
        snprintf(path, sizeof path, "HD0.1:/%s/%s", dir, sn);
        r = write_file(path, buf, len);
    }
    if (r) {
        snprintf(path, sizeof path, "HD0.1:/%s", sn);
        r = write_file(path, buf, len);
    }
    snprintf(where, wmax, "%s", path);
    return r;
}

static struct gui_download_window *dl_create(download_context *ctx, struct gui_window *parent)
{
    struct gui_download_window *d = calloc(1, sizeof *d);
    const char *fn;
    if (!d) return NULL;
    d->ctx = ctx;
    d->parent = parent;
    fn = download_context_get_filename(ctx);
    if (!fn || !fn[0]) {
        nsurl *u = download_context_get_url(ctx);
        fn = u ? nsurl_access(u) : "DESCARGA";
    }
    clean_name(fn, d->name, sizeof d->name);
    status(parent, "Descargando %s...", d->name, 0);
    return d;
}

/* extension por el contenido (nombre sin extension o con una rara): igual que COSMOS */
static const char *sniff_ext(const unsigned char *v, size_t n)
{
    if (n >= 3 && !memcmp(v, "ID3", 3)) return "MP3";
    if (n >= 2 && v[0] == 0xFF && (v[1] & 0xE0) == 0xE0 && (v[1] & 0x06)) return "MP3";
    if (n >= 4 && !memcmp(v, "OggS", 4)) return "OGG";
    if (n >= 4 && !memcmp(v, "fLaC", 4)) return "FLAC";
    if (n >= 12 && !memcmp(v, "RIFF", 4) && !memcmp(v + 8, "WAVE", 4)) return "WAV";
    if (n >= 12 && !memcmp(v, "RIFF", 4) && !memcmp(v + 8, "AVI ", 4)) return "AVI";
    if (n >= 8 && !memcmp(v + 4, "ftyp", 4)) return (n >= 11 && !memcmp(v + 8, "M4A", 3)) ? "M4A" : "MP4";
    if (n >= 4 && v[0] == 0x1A && v[1] == 0x45 && v[2] == 0xDF && v[3] == 0xA3) return "MKV";
    if (n >= 3 && !memcmp(v, "FLV", 3)) return "FLV";
    return 0;
}

static nserror dl_data(struct gui_download_window *d, const char *data, unsigned int size)
{
    if (d->len + size > DL_MAX) return NSERROR_NOMEM;
    if (d->len + size > d->cap) {
        size_t nc = d->cap ? d->cap : 1u << 20;
        char *nb;
        while (nc < d->len + size) nc *= 2;
        nb = realloc(d->buf, nc);
        if (!nb) return NSERROR_NOMEM;
        d->buf = nb; d->cap = nc;
    }
    memcpy(d->buf + d->len, data, size);
    d->len += size;
    if (d->parent && guit->window->set_status && (d->len >> 16) != ((d->len - size) >> 16)) {   /* cada 64 KB */
        char m[160];
        snprintf(m, sizeof m, "Descargando %s: %lu KB...", d->name, (unsigned long)(d->len >> 10));
        guit->window->set_status(d->parent, m);
    }
    return NSERROR_OK;
}

static void dl_free(struct gui_download_window *d)
{
    download_context_destroy(d->ctx);
    free(d->buf);
    free(d);
}

static void dl_error(struct gui_download_window *d, const char *msg)
{
    if (d->parent && guit->window->set_status) {
        char m[200];
        snprintf(m, sizeof m, "Error al descargar %s: %s", d->name, msg ? msg : "?");
        guit->window->set_status(d->parent, m);
    }
    dl_free(d);
}

static void dl_done(struct gui_download_window *d)
{
    const char *ext = ext_of(d->name), *dir = "DOWNLOADS";
    const unsigned char *b = (const unsigned char *)d->buf;
    char where[160];
    int bvc = (d->len >= 4 && !memcmp(b, "BVC1", 4)) || !strcasecmp(ext, "BVC");
    int pcbm = d->len >= 16 && !memcmp(b, "PCBM", 4);
    int r;
    if (!bvc && !pcbm && !in_list(ext, media_ext) && strcasecmp(ext, "BIN")) {
        const char *se = sniff_ext(b, d->len);          /* "amclassical_two" era un MP3: se guarda como MP3 en VIDEOS */
        if (se) {
            char *dot = strrchr(d->name, '.');
            size_t keep = dot ? (size_t)(dot - d->name) : strlen(d->name);
            if (keep > 8) keep = 8;                     /* el nombre se recorta, la extension NUNCA */
            snprintf(d->name + keep, sizeof d->name - keep, ".%s", se);
            ext = ext_of(d->name);
        }
    }

    if (!d->len) { status(d->parent, "%s: el servidor no mando nada", d->name, 0); dl_free(d); return; }
    if (bvc) dir = "VIDEOS";
    else if (pcbm || !strcasecmp(ext, "BIN")) dir = pcbm ? "APPS" : "DOWNLOADS";
    else if (in_list(ext, media_ext)) dir = "VIDEOS";
    r = save_file(dir, d->name, d->buf, d->len, where, sizeof where);

    if (bvc && !r && d->len >= 32 && !memcmp(b, "BVC1", 4)) {
        if (!bos_win_mode || !binwin_busy(0x40000000ull)) {
            free(play_buf);                      /* el video se queda en memoria para PLAY (modo MEM:) */
            play_buf = d->buf; play_len = d->len;
            d->buf = 0;
            status(d->parent, "Guardado %s (video: se reproduce)", where, 0);
        } else
            status(d->parent, "Guardado %s (cierra el programa con ventana para verlo)", where, 0);
    } else if (r)
        status(d->parent, "No pude guardar %s en el disco", d->name, 0);
    else if (pcbm)
        status(d->parent, "Guardado %s: ya sale en el escritorio (carpeta APPS)", where, 0);
    else
        status(d->parent, "Guardado %s", where, 0);
    dl_free(d);
}

/* desde el escritorio (w_frame) o la consola: si hay un video por reproducir, lo deja en 0x9000000, pone
 * K->args = "MEM:bytes" y devuelve 1 (quien llama lanza PLAY.APP). */
int bos_play_prepare(void)
{
    const struct kapi *K = libc_kapi();
    if (!play_buf) return 0;
    if (play_len > 0x2000000u || (bos_win_mode && binwin_busy(0x40000000ull))) { free(play_buf); play_buf = 0; return 0; }
    memcpy((void *)VIDEO_BANK, play_buf, play_len);
    snprintf((char *)K->args, 160, "MEM:%lu", (unsigned long)play_len);
    free(play_buf);
    play_buf = 0; play_len = 0;
    return 1;
}

int bos_play_pending(void) { return play_buf != 0; }

static struct gui_download_table dl_table = { .create = dl_create, .data = dl_data, .error = dl_error, .done = dl_done };
struct gui_download_table *bos_download_table = &dl_table;
