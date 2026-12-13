/* guiimg.c - decodificador de imagenes del escritorio (PNG, JPG, GIF animado, BMP) con stb_image.
 * Va enlazado dentro de GUI.SYS. No hay malloc en un modulo: todo sale de un "monton" que el escritorio
 * presta (un banco de RAM de 32 MB, ver gui_wall.h); se tira entero al terminar, asi que free no hace nada. */
#include <stddef.h>

static unsigned char *hp, *hend, *ht;

/* Dos zonas: lo grande crece desde abajo (hp) y lo chico desde arriba (ht). Asi el GIF animado puede ir
 * agrandando su arreglo de cuadros en su lugar aunque entre cuadro y cuadro tambien agrande la lista de
 * tiempos. Cada bloque lleva su tamano delante. */
#define GI_SMALL 65536
static void *gi_malloc(size_t n)
{
    unsigned char *p;
    n = (n + 15) & ~(size_t)15;
    if (!hp || (size_t)(ht - hp) < n + 16)
        return 0;
    if (n < GI_SMALL) {
        ht -= n + 16;
        *(size_t *)ht = n;
        return ht + 16;
    }
    p = hp + 16;
    *(size_t *)hp = n;
    hp += n + 16;
    return p;
}

static void *gi_realloc(void *old, size_t n)
{
    unsigned char *o = old, *p;
    size_t on, i;
    if (!o)
        return gi_malloc(n);
    on = *(size_t *)(o - 16);
    if (o + on == hp) {                         /* el ultimo de los grandes: crece en su lugar */
        size_t nn = (n + 15) & ~(size_t)15;
        if (nn <= on) return o;
        if ((size_t)(ht - o) < nn) return 0;
        *(size_t *)(o - 16) = nn;
        hp = o + nn;
        return o;
    }
    if (n <= on) return o;
    p = gi_malloc(n);
    if (!p) return 0;
    for (i = 0; i < on; i++) p[i] = o[i];
    return p;
}

void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);

#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_ASSERT(x) ((void)0)
#define STBI_MALLOC(n) gi_malloc(n)
#define STBI_REALLOC(p, n) gi_realloc(p, n)
#define STBI_FREE(p) ((void)(p))
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../tools/netsurf/stb_image.h"

/* Decodifica data[len] usando heap[cap] como memoria. Devuelve los pixeles RGBA (frames seguidos, w*h*4 cada uno)
 * o 0. delays: ms de cada cuadro (solo GIF; si no, 0). */
unsigned char *guiimg_decode(const unsigned char *data, int len, unsigned char *heap, unsigned long cap,
                             int *w, int *h, int *frames, int **delays)
{
    int comp;
    hp = heap;
    hend = heap + cap;
    ht = hend;
    *frames = 1;
    *delays = 0;
    if (len > 6 && data[0] == 'G' && data[1] == 'I' && data[2] == 'F')
        return stbi_load_gif_from_memory(data, len, delays, w, h, frames, &comp, 4);
    return stbi_load_from_memory(data, len, w, h, &comp, 4);
}

/* lo que ocupa lo decodificado hasta ahora (para saber cuanta memoria quedo libre) */
unsigned long guiimg_used(unsigned char *heap) { return (unsigned long)(hp - heap); }

int abs(int x) { return x < 0 ? -x : x; }
