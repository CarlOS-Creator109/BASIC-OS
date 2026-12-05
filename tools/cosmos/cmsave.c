/* cmsave.c - COSMOS guarda en el disco lo que baja (videos .MP4 para MPLAY): HDn.1:/VIDEOS/NOMBRE
 * Usa sys/fatw.h, que le pide al kernel que escriba (K->fsop). Va en su propio archivo y se compila sin SSE
 * (-mgeneral-regs-only): las llamadas a la BIOS de los discos apagan SSE y el resto de COSMOS lo vuelve a
 * prender (sse_on). GPL-3.0-or-later. */
#include "kapi.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

static const struct kapi *K;

#include "sys/fatw.h"

/* guarda data[size] como HDn.1:/<carpeta>/<name>. dir11 = carpeta en formato FAT ("VIDEOS     ").
 * where (>= 80 bytes) recibe la ruta. 0 = bien; 100 = no hay disco donde guardar; 4 = disco lleno; 5 = otro error */
int cm_save(const struct kapi *k, const char *dir11, const char *name, const void *data, unsigned size, char *where)
{
    int r, i, j = 0;
    K = k;
    fw_init();
    if (!fw.ok)
        return 100;
    r = fw_save_in(dir11, name, (const u8 *)data, size);
    if (where) {
        for (i = 0; fw.dev[i]; i++) where[j++] = fw.dev[i];
        where[j++] = '.'; where[j++] = fw.pn ? fw.pn : '1'; where[j++] = ':'; where[j++] = '/';
        for (i = 0; i < 8 && dir11[i] != ' '; i++) where[j++] = dir11[i];
        where[j++] = '/';
        for (i = 0; name[i] && j < 79; i++) where[j++] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i]);
        where[j] = 0;
    }
    (void)fw_delete;
    (void)fw_spec;
    (void)fw_save;
    return r;
}
