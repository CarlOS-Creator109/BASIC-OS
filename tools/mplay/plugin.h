/* plugin.h - plugins de decodificadores para MPLAY (por ejemplo MPLAYAV1.BIN con dav1d)
 *
 * Un plugin es un .BIN aparte que MPLAY carga solo cuando hace falta (un video AV1 y FFmpeg no tiene con que leerlo).
 * Se guarda junto a MPLAY.BIN en la carpeta APPS (PKG lo baja como cualquier paquete). Es REUBICABLE: enlazado a
 * 0x9000000 con su tabla RLOC (tools/mkreloc), y el kernel lo pone en sus propios bancos (K->binload, kapi 13).
 * Formato: la cabecera PCBM normal (firma, fin, entrada, base = 0x9000000) y justo detras la firma 'MPPL' (PKG la mira
 * para no ejecutarlo como programa). La entrada no recibe nada y devuelve un
 * puntero a struct mp_plugin. El plugin trae su propia musl (enlazada estatica) y usa la capa Linux de MPLAY: malloc,
 * errno, etc. funcionan igual porque comparten SYSCALL y el puntero de hilo.
 */
#ifndef MPLAY_PLUGIN_H
#define MPLAY_PLUGIN_H
#include <stdint.h>
#include <stddef.h>

#define MPPL_MAGIC   0x4C50504Du             /* 'MPPL' */
#define MPPL_VERSION 1

enum { MP_YUV420P = 0, MP_YUV420P10, MP_YUV422P, MP_YUV422P10, MP_YUV444P, MP_YUV444P10, MP_GRAY8, MP_GRAY10 };

struct mp_picture {
    int w, h, fmt;
    uint8_t *data[3];
    ptrdiff_t stride[3];
    int64_t pts;
    void *priv;                               /* del plugin (para release) */
};

/* MPLAY le pasa a la entrada del plugin su propia memoria (malloc de su musl, la que ya esta en marcha): el plugin trae
 * otra musl entera pero sin arrancar (nadie llama a su __libc_start_main), y su malloc no sirve. Con esto, todo lo que
 * dav1d pide sale del mismo monticulo que el de MPLAY. */
#define MPHOST_MAGIC 0x4F48504Du             /* 'MPHO' */
struct mp_host {
    uint32_t magic, version;
    void *(*malloc)(size_t);
    void  (*free)(void *);
    void *(*calloc)(size_t, size_t);
    void *(*realloc)(void *, size_t);
    int   (*posix_memalign)(void **, size_t, size_t);
};

struct mp_plugin {
    uint32_t magic, version;
    const char *name;                         /* "AV1 (dav1d 1.5.1)" */
    const char *codec;                        /* nombre del codec de FFmpeg que cubre: "av1" */
    void *(*open)(const uint8_t *extradata, int size);
    int  (*send)(void *h, const uint8_t *data, int size, int64_t pts);   /* 0 = bien, 1 = antes saca cuadros (get), <0 = error */
    int  (*get)(void *h, struct mp_picture *out);                        /* 1 = hay cuadro, 0 = no, <0 = error */
    void (*release)(void *h, struct mp_picture *p);
    void (*flush)(void *h);
    void (*close)(void *h);
};
#endif
