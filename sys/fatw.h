/* fatw.h - donde guardan sus archivos PKG, BCC y COSMOS: HDn.1:/APPS/ (o otra carpeta de la raiz).
 * GPL-2.0-or-later.
 *
 * Busca el disco del sistema y le pide al KERNEL que escriba, con K->fsop. Nada mas.
 *
 * Antes este archivo llevaba dentro un escritor FAT16 entero (unos 250 lineas: FAT, raiz, clusters, entradas 8.3),
 * de cuando el kernel solo sabia leer. Desde la kapi v9 el kernel escribe BFS y desde la v10 tambien FAT16 y FAT32
 * CON nombres largos, asi que ese escritor ya no se usaba nunca: fw_init() veia la particion en el MBR, ponia
 * fw.bfs = 1 y delegaba. Era un segundo camino para lo mismo, peor que el del kernel y sin que nadie lo probara.
 * Si hace falta volver a verlo, esta en el historial de git (hasta V1.4).
 *
 * Se incluye una vez, despues de definir K (const struct kapi *) y los tipos u8/u16/u32. Ya NO hace falta
 * reservarle zonas de RAM (las FW_FAT / FW_ROOT / FW_BUF / FW_SCR de antes): el kernel usa las suyas.
 */
#ifndef FATW_H
#define FATW_H

static struct {
    int ok, bfs;                        /* bfs: lo escribe el kernel (siempre, hoy); se deja por los clientes */
    char dev[8], pn;                    /* "HD0", "USB0"... y el numero de particion ('1'..'4') */
} fw;

/* "HD0.1:/CARPETA/archivo" (o "HD0.1:/CARPETA" si name = 0) */
static void fw_bspec(char *o, const char *dir11, const char *name)
{
    int j = 0, i;
    for (i = 0; fw.dev[i]; i++) o[j++] = fw.dev[i];
    o[j++] = '.'; o[j++] = fw.pn ? fw.pn : '1'; o[j++] = ':'; o[j++] = '/';
    for (i = 0; i < 8 && dir11[i] && dir11[i] != ' '; i++) o[j++] = dir11[i];
    if (name) {
        o[j++] = '/';
        for (i = 0; name[i] && j < 60; i++) o[j++] = name[i];
    }
    o[j] = 0;
}

static void fw_spec(char *out, const char *file)      /* "HD0.1:/APPS/NOMBRE" */
{
    fw_bspec(out, "APPS       ", file);
}

/* La marca del disco de BASIC-OS: un archivo en la raiz de la particion BFS. Se busca primero este, asi se
 * encuentra la USB de arranque aunque la BIOS la ponga como HD1 o no la marque como de arranque. */
#define PUNTER_FILE "THEPUNTER.TXT"
#define PUNTER_SIG  "BASIC-OS File Punther"

static void fw_init(void)
{
    static u8 s0[512];
    int i, nd = 0;
    u32 ndev;
    char name[8];

    fw.ok = 0;
    fw.bfs = 0;
    fw.pn = '1';
    if (K->ver < 10 || !K->fsop)                    /* sin K->fsop no hay donde guardar: el kernel es viejo */
        return;
    /* Que disco usar: no basta la marca de arranque de la BIOS (en una PC con disco SATA propio, la USB
     * puede salir como HD1, o sin la marca). Se busca por contenido, en este orden:
     *   0) el disco BFS que tenga /THEPUNTER.TXT con la firma "BASIC-OS File Punther" (la marca del sistema)
     *   1) el de arranque que ademas tenga una particion BFS
     *   2) cualquier disco escribible con una particion BFS
     *   3) el de arranque aunque no tenga BFS (ahi la particion sera FAT16 o FAT32) */
    {
        int pass;
        for (pass = 0; pass <= 3 && !nd; pass++)
            for (ndev = 0; ndev < 16 && !nd; ndev++) {
                char line[64];
                int k = 0, fl;
                if (!K->drive_line((int)ndev, line))
                    continue;
                while (line[k] && line[k] != ' ' && k < 7) { name[k] = line[k]; k++; }
                name[k] = 0;
                fl = K->blk(name, 3, 0, 0, 0);
                if (fl < 0 || !(fl & 2))
                    continue;                               /* solo discos que se pueden escribir */
                if (pass == 3) { if ((fl & 3) == 3) nd = 1; continue; }
                if (pass == 1 && !(fl & 1))
                    continue;
                if (!K->blk(name, 0, 0, 1, s0) && s0[510] == 0x55 && s0[511] == 0xAA)
                    for (i = 0; i < 4; i++) {
                        if (s0[0x1BE + 16 * i + 4] != 0xB0) continue;
                        if (pass == 0) {                     /* ademas tiene que estar la marca */
                            char spec[40], mark[64];
                            unsigned tot = 0;
                            int q = 0, j, n;
                            for (j = 0; name[j]; j++) spec[q++] = name[j];
                            spec[q++] = '.'; spec[q++] = (char)('1' + i); spec[q++] = ':'; spec[q++] = '/';
                            for (j = 0; PUNTER_FILE[j]; j++) spec[q++] = PUNTER_FILE[j];
                            spec[q] = 0;
                            n = K->read(spec, mark, (int)sizeof mark - 1, &tot);
                            if (n < (int)sizeof PUNTER_SIG - 1) continue;
                            for (j = 0; PUNTER_SIG[j] && mark[j] == PUNTER_SIG[j]; j++) ;
                            if (PUNTER_SIG[j]) continue;
                        }
                        nd = 1;
                        break;
                    }
            }
    }
    if (!nd)
        return;
    for (i = 0; name[i]; i++) fw.dev[i] = name[i];
    fw.dev[i] = 0;
    if (K->blk(fw.dev, 0, 0, 1, s0) || s0[510] != 0x55 || s0[511] != 0xAA)
        return;
    /* la primera particion que el kernel sepa escribir: BFS (0xB0), FAT32 (0x0B/0x0C) o FAT16 (4/6/0x0E) */
    for (i = 0; i < 4; i++) {
        u8 t = s0[0x1BE + 16 * i + 4];
        if (t == 0xB0 || t == 0x0B || t == 0x0C || t == 4 || t == 6 || t == 0x0E) {
            fw.bfs = 1;
            fw.ok = 1;
            fw.pn = (char)('1' + i);
            return;
        }
    }
}

/* guarda data[size] como HDn.1:/CARPETA/nombre (dir11 = nombre de la carpeta, 11 letras estilo FAT). 0 = bien */
static int fw_save_in(const char *dir11, const char *name, const u8 *data, u32 size)
{
    char sp[72];
    int r;
    if (!fw.ok)
        return 1;
    fw_bspec(sp, dir11, 0);
    K->fsop(FSOP_MKDIR, sp, 0, 0, 0);               /* si ya existe, da igual */
    fw_bspec(sp, dir11, name);
    r = K->fsop(FSOP_WRITE, sp, data, size, 0);
    return r ? (r == -8 ? 4 : 5) : 0;               /* 4 = disco lleno (como antes), 5 = otro error */
}

/* guarda data[size] como HDn.1:/APPS/nombre. 0 = bien */
static int fw_save(const char *name, const u8 *data, u32 size) { return fw_save_in("APPS       ", name, data, size); }

static int fw_delete(const char *name)
{
    char sp[72];
    if (!fw.ok)
        return 1;
    fw_bspec(sp, "APPS       ", name);
    return K->fsop(FSOP_REMOVE, sp, 0, 0, 0) ? 2 : 0;
}

#endif
