/* blk.c - dispositivos de bloques
 *
 * Los discos ATA/SATA/IDE y las disqueteras los ve la BIOS (en el modo en que este
 * configurada la controladora), y aqui se leen con INT 13h: extendido (AH=42h) cuando
 * existe y CHS (AH=02h) en disquetes. Las lectoras USB se anaden desde usb.c con su
 * propia funcion de lectura.
 */
#include "kernel.h"
#include "kapi.h"                               /* RAM_ALLOC / RAM_FREE (ISO live) */

#define MAXBLK 16
#define EDD_BUF  0x8F60
#define DAP      0x8F40

static struct blk devs[MAXBLK];
static int ndev;
static int probed;

static void set_name(struct blk *b, const char *pre, int n)
{
    int i = 0;
    while (*pre)
        b->name[i++] = *pre++;
    b->name[i++] = (char)('0' + n);
    b->name[i] = 0;
}

void blk_add(struct blk *b)
{
    int n = 0, i, len = 0;
    if (ndev >= MAXBLK)
        return;
    while (b->name[len] && !(b->name[len] >= '0' && b->name[len] <= '9'))
        len++;
    for (i = 0; i < ndev; i++) {                  /* numerar por tipo: CD0, CD1, USB0... */
        int k;
        for (k = 0; k < len && devs[i].name[k] == b->name[k]; k++)
            ;
        if (k == len && devs[i].name[len] >= '0' && devs[i].name[len] <= '9')
            n++;
    }
    devs[ndev] = *b;
    devs[ndev].name[len] = (char)('0' + n);
    devs[ndev].name[len + 1] = 0;
    ndev++;
}

static int geometry(struct blk *b)
{
    struct bregs r;
    r.ax = 0x0800;
    r.bx = 0;
    r.cx = 0;
    r.dx = (u16)b->bios;
    r.si = 0;
    if (bios_int13(&r))
        return 0;
    b->spt = r.cx & 0x3F;
    b->heads = (u32)(r.dx >> 8) + 1;
    b->cyls = (u32)(((r.cx >> 6) & 3) << 8 | (r.cx >> 8)) + 1;
    return b->spt != 0;
}

static void probe(void)
{
    struct bregs r;
    struct blk b;
    int n, count, boot;

    if (probed)
        return;
    probed = 1;
    boot = *(volatile u8 *)0x5FF0;

    r.ax = 0x0800; r.bx = 0; r.cx = 0; r.dx = 0; r.si = 0;     /* disqueteras */
    count = 0;
    if (!bios_int13(&r))
        count = r.dx & 0xFF;
    for (n = 0; n < count && n < 2; n++) {
        memset(&b, 0, sizeof b);
        b.bios = n;
        b.bps = 512;
        if (!geometry(&b))
            continue;
        b.sectors = (u64)b.cyls * b.heads * b.spt;
        b.boot = (boot == n);
        set_name(&b, "FD", n);
        blk_add(&b);
    }

    r.ax = 0x0800; r.bx = 0; r.cx = 0; r.dx = 0x80; r.si = 0;  /* discos duros */
    count = 0;
    if (!bios_int13(&r))
        count = r.dx & 0xFF;
    if (boot >= 0x80 && boot - 0x80 >= count)
        count = boot - 0x80 + 1;                  /* la unidad de arranque siempre */
    if (count > 8)
        count = 8;
    for (n = 0; n < count; n++) {
        memset(&b, 0, sizeof b);
        b.bios = 0x80 + n;
        b.bps = 512;
        r.ax = 0x4100; r.bx = 0x55AA; r.cx = 0; r.dx = (u16)b.bios; r.si = 0;
        if (!bios_int13(&r) && r.bx == 0xAA55 && (r.cx & 1)) {
            u8 *eb = (u8 *)EDD_BUF;
            memset(eb, 0, 0x42);
            eb[0] = 0x1E;
            r.ax = 0x4800; r.dx = (u16)b.bios; r.si = EDD_BUF;
            if (!bios_int13(&r)) {
                u32 bps = (u32)eb[0x18] | ((u32)eb[0x19] << 8);
                u64 sec = 0;
                int k;
                for (k = 7; k >= 0; k--)
                    sec = (sec << 8) | eb[0x10 + k];
                if (bps) {
                    b.edd = 1;
                    b.bps = bps;
                    b.sectors = sec;
                }
            }
        }
        geometry(&b);
        if (!b.edd) {
            if (!b.spt)
                continue;                         /* no hay tal unidad */
            b.sectors = (u64)b.cyls * b.heads * b.spt;
        }
        b.boot = (boot == b.bios);
        set_name(&b, "HD", n);
        blk_add(&b);
    }

    atapi_probe();                                /* lectoras IDE (ATAPI) en los puertos clasicos */
    usb_probe();                                  /* lectoras y memorias USB (EHCI) */
}

int blk_count(void)
{
    probe();
    return ndev;
}

struct blk *blk_get(int i)
{
    probe();
    return (i >= 0 && i < ndev) ? &devs[i] : NULL;
}

int blk_find(const char *name, int len)
{
    int i, k;
    probe();
    for (i = 0; i < ndev; i++) {
        for (k = 0; k < len; k++) {
            char c = name[k];
            if (c >= 'a' && c <= 'z')
                c = (char)(c - 32);
            if (devs[i].name[k] != c)
                break;
        }
        if (k == len && !devs[i].name[len])
            return i;
    }
    return -1;
}

static int bios_xfer(struct blk *b, u64 lba, int n, void *buf, int wr)
{
    struct bregs r;
    int tries, err = 1, per = 65536 / (int)b->bps, done = 0;

    while (done < n) {
        int c = n - done < per ? n - done : per;
        u64 cur = lba + (u64)done;
        err = 1;
        if (wr)
            memcpy((void *)BOUNCE_BUF, (u8 *)buf + (size_t)done * b->bps, (size_t)(b->edd ? c : 1) * b->bps);
        for (tries = 0; tries < 3 && err; tries++) {
            if (b->edd) {
                u8 *d = (u8 *)DAP;
                int k;
                memset(d, 0, 16);
                d[0] = 0x10;
                d[2] = (u8)c;                     /* sectores */
                d[6] = (u8)(BOUNCE_SEG & 0xFF);   /* buffer = BOUNCE_SEG:0000 */
                d[7] = (u8)(BOUNCE_SEG >> 8);
                for (k = 0; k < 8; k++)
                    d[8 + k] = (u8)(cur >> (8 * k));
                r.ax = wr ? 0x4300 : 0x4200; r.bx = 0; r.cx = 0; r.dx = (u16)b->bios; r.si = DAP;
                err = bios_int13(&r);
            } else {
                u32 spt = b->spt, hd = b->heads, cyl, t, h, s;
                if (!spt || !hd)
                    return 1;
                c = 1;                            /* CHS: un sector por llamada */
                cyl = (u32)(cur / (spt * hd));
                t = (u32)(cur % (spt * hd));
                h = t / spt;
                s = t % spt + 1;
                if (cyl > 1023)
                    return 1;
                r.ax = wr ? 0x0301 : 0x0201;
                r.bx = 0;
                r.cx = (u16)(((cyl & 0xFF) << 8) | ((cyl >> 2) & 0xC0) | s);
                r.dx = (u16)((h << 8) | (u32)b->bios);
                r.si = 0;
                err = bios_int13(&r);
            }
            if (err) {
                r.ax = 0; r.dx = (u16)b->bios; r.bx = 0; r.cx = 0; r.si = 0;
                bios_int13(&r);                   /* reiniciar la unidad */
            }
        }
        if (err)
            return 1;
        if (!wr)
            memcpy((u8 *)buf + (size_t)done * b->bps, (void *)BOUNCE_BUF, (size_t)c * b->bps);
        done += c;
    }
    return 0;
}

int blk_read(struct blk *b, u64 lba, int n, void *buf)
{
    if (!b || n <= 0)
        return 1;
    if (b->ram) {
        if (lba + (u64)n > b->sectors) return 1;
        memcpy(buf, b->ram + lba * 512, (size_t)n * 512);
        return 0;
    }
    if (b->rd)
        return b->rd(b, lba, n, buf);
    return bios_xfer(b, lba, n, buf, 0);
}

/* escritura por BIOS (solo discos que ve la BIOS: no USB nativo ni CD) */
int blk_write(struct blk *b, u64 lba, int n, const void *buf)
{
    if (b && b->ram && n > 0) {
        if (lba + (u64)n > b->sectors) return 1;
        memcpy(b->ram + lba * 512, buf, (size_t)n * 512);
        return 0;
    }
    if (!b || n <= 0 || b->rd || b->scsi || b->bps != 512)
        return 1;
    return bios_xfer(b, lba, n, (void *)buf, 1);
}

/* kapi: op 0 leer, 1 escribir, 2 sectores (tope 2^31-1), 3 banderas (1 = BOOT, 2 = se puede escribir) */
int blk_api(const char *name, int op, u64 lba, unsigned n, void *buf)
{
    struct blk *b = blk_get(blk_find(name, (int)strlen(name)));
    if (!b)
        return -1;
    if (op == 0 || op == 1) {
        g_io_prog++;
        io_pump();
        g_io_prog--;
        return op == 0 ? blk_read(b, lba, (int)n, buf) : blk_write(b, lba, (int)n, buf);
    }
    if (op == 2)
        return b->sectors > 0x7FFFFFFFull ? 0x7FFFFFFF : (int)b->sectors;
    return (b->boot ? 1 : 0) | ((b->ram || (!b->rd && !b->scsi && b->bps == 512)) ? 2 : 0) | (b->ram ? 4 : 0);
}

/* ---- ISO live ----
 * La ISO arranca con emulacion de DISCO DURO de El Torito: la BIOS presenta la imagen del CD como la unidad 0x80,
 * asi que el MBR, stage2 y el kernel arrancan igual que desde un USB. Pero eso es de solo lectura y lento (un CD),
 * asi que aqui se copia el disco ENTERO a RAM y desde entonces HD0 se lee y escribe en memoria: SAVE, PKG y
 * las carpetas funcionan, y nada se queda al apagar. INSTALL lo pasa a un disco de verdad.
 * Se reconoce preguntandole a la BIOS (INT 13h AX=4B01h) si la unidad de arranque es emulada. */
int blk_live(void (*prog)(int pct))
{
    struct bregs r;
    struct blk *b = 0;
    u8 *pk = (u8 *)EDD_BUF;
    u64 bytes, done, bank;
    unsigned banks;
    int i, last = -1;
    probe();
    for (i = 0; i < ndev; i++)
        if (devs[i].boot && devs[i].bios >= 0x80 && !devs[i].rd) { b = &devs[i]; break; }
    if (!b || !b->sectors)
        return 0;
    memset(pk, 0, 0x14);
    pk[0] = 0x13;
    r.ax = 0x4B01; r.bx = 0; r.cx = 0; r.dx = (u16)b->bios; r.si = EDD_BUF;
    if (bios_int13(&r) || (pk[1] & 15) != 4 || pk[2] != (u8)b->bios)
        return 0;                                 /* no es un CD con emulacion de disco duro */
    {   /* hasta donde termina la ultima particion: la BIOS redondea el tamano del disco emulado a su geometria y
         * leer esa cola (que no esta en el CD) daria error */
        u8 *mbr = (u8 *)BOUNCE_BUF + 0x8000;
        u64 need = 0;
        if (bios_xfer(b, 0, 1, mbr, 0) == 0 && mbr[510] == 0x55 && mbr[511] == 0xAA)
            for (i = 0; i < 4; i++) {
                const u8 *e = mbr + 446 + i * 16;
                u64 st = (u64)e[8] | (u64)e[9] << 8 | (u64)e[10] << 16 | (u64)e[11] << 24;
                u64 n = (u64)e[12] | (u64)e[13] << 8 | (u64)e[14] << 16 | (u64)e[15] << 24;
                if (e[4] && st + n > need) need = st + n;
            }
        if (need && need < b->sectors) b->sectors = need;
    }
    bytes = b->sectors * 512;
    banks = (unsigned)((bytes + 0x1FFFFFFull) / 0x2000000ull);
    bank = ram_api(RAM_ALLOC, 0, banks, "LIVE");
    if (!bank)
        return 0;                                 /* sin RAM: sigue leyendo del CD (solo lectura) */
    {   /* Mas rapido: leer la imagen directo del CD con el driver ATAPI del kernel (sin pasar por la BIOS en cada
         * bloque). El paquete de El Torito dice en que sector de 2048 bytes del CD empieza (bytes 4-7). Solo si el
         * primer sector coincide con lo que da la BIOS; si no (o no hay CD0: SATA en AHCI), por la BIOS. */
        u32 ilba = (u32)pk[4] | (u32)pk[5] << 8 | (u32)pk[6] << 16 | (u32)pk[7] << 24;
        u8 *dst = (u8 *)(unsigned long)bank;
        struct blk *cd = 0;
        for (i = 0; i < ndev; i++)
            if (devs[i].rd && devs[i].bps == 2048 && devs[i].name[0] == 'C') { cd = &devs[i]; break; }
        if (cd && ilba && cd->rd(cd, ilba, 1, dst) == 0 && bios_xfer(b, 0, 1, (u8 *)BOUNCE_BUF + 0x8000, 0) == 0 &&
            memcmp(dst, (u8 *)BOUNCE_BUF + 0x8000, 512) == 0) {
            u64 cdsec = (b->sectors + 3) / 4;           /* en sectores de 2048 */
            for (done = 0; done < cdsec; ) {
                int c = cdsec - done > 32 ? 32 : (int)(cdsec - done);
                if (cd->rd(cd, ilba + done, c, dst + done * 2048)) break;
                done += (u64)c;
                if (prog && (int)(done * 100 / cdsec) != last) prog(last = (int)(done * 100 / cdsec));
            }
            if (done >= cdsec) goto copiado;
            last = -1;                                  /* fallo a la mitad: se repite por la BIOS */
        }
    }
    for (done = 0; done < b->sectors; ) {
        int c = b->sectors - done > 128 ? 128 : (int)(b->sectors - done);
        if (bios_xfer(b, done, c, (u8 *)(unsigned long)bank + done * 512, 0)) {
            ram_api(RAM_FREE, bank, 0, 0);
            return 0;
        }
        done += (u64)c;
        if (prog && (int)(done * 100 / b->sectors) != last) prog(last = (int)(done * 100 / b->sectors));
    }
copiado:
    b->ram = (u8 *)(unsigned long)bank;
    return 1;
}

static char *putnum(char *o, u64 v)
{
    char t[24];
    int i = 0;
    if (!v)
        t[i++] = '0';
    while (v) {
        t[i++] = (char)('0' + v % 10);
        v /= 10;
    }
    while (i)
        *o++ = t[--i];
    return o;
}

/* Linea de DRIVES para el dispositivo i */
int blk_line(int i, char *out)
{
    struct blk *b = blk_get(i);
    char *o = out;
    u64 mb;
    const char *s;

    if (!b)
        return 0;
    for (s = b->name; *s; s++)
        *o++ = *s;
    *o++ = ' ';
    mb = b->sectors * b->bps / (1024 * 1024);
    if (mb >= 10240) {
        o = putnum(o, mb / 1024);
        *o++ = 'G'; *o++ = 'B';
    } else {
        o = putnum(o, mb);
        *o++ = 'M'; *o++ = 'B';
    }
    *o++ = ' ';
    if (b->bps != 512) {
        o = putnum(o, b->bps);
        *o++ = 'B'; *o++ = '/'; *o++ = 'S'; *o++ = 'E'; *o++ = 'C'; *o++ = ' ';
    }
    if (b->boot) {
        const char *t = "BOOT";
        while (*t)
            *o++ = *t++;
    }
    *o = 0;
    return 1;
}

struct blk *blk_boot_ram(void)                   /* la unidad de arranque, si es la copia en RAM de la ISO live */
{
    int i;
    for (i = 0; i < ndev; i++)
        if (devs[i].boot && devs[i].ram) return &devs[i];
    return 0;
}
