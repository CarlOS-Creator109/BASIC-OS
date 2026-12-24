/* ahci.c - discos SATA directo por la controladora AHCI, con DMA, sin pasar por la BIOS.
 *
 * Por que: cada lectura por INT 13h baja a modo real, reprograma el PIC y el PIT, apaga las interrupciones y para a
 * todos los nucleos (el candado del kernel). Aqui la controladora copia los sectores sola a la RAM.
 *
 * Como, con cuidado (DISCO AHCI lo enciende, DISCO BIOS lo apaga, DISCO dice como esta):
 *  - De fabrica, solo LECTURAS; las escrituras van por la BIOS. DISCO AHCI ESCRIBE (0008) las pasa tambien, despues de
 *    una prueba: en el disco de arranque se cambia el sector de la configuracion por AHCI, se lee por la BIOS y se deja
 *    como estaba; en los demas se reescribe un sector con lo mismo que tenia. Si una escritura falla NO se repite por la
 *    BIOS (no se sabe cuanto llego): se avisa del error y ese disco deja de usar AHCI.
 *  - ahci_flush (FLUSH CACHE EXT) hace que el disco pase al plato lo que tenga en su cache. BOSFS lo pide en su diario.
 *    Sirve tambien si las escrituras van por la BIOS: la cache es del disco, no del camino.
 *  - Ni la BIOS ni AHCI guardan nada en la RAM (blk.c escribe al momento): se lee lo mismo por los dos lados.
 *  - La imagen super (tools/super) engancha la INT 13h y le presenta a la BIOS un disco "virtual": los sectores
 *    0-4095 son los de la zona del sistema elegido (base + lba) y del 4096 en adelante los de la particion compartida
 *    (part + lba - 4096). El gancho lleva la firma "SUP" y esos dos numeros; aqui se leen del vector de la INT 13h y
 *    cada lectura se traduce igual (y se parte si cruza el sector 4096). Sin esto AHCI leia el disco crudo.
 *  - Solo se engancha a un disco de la BIOS (HD0...) si es el mismo: igual numero de sectores (IDENTIFY) y los mismos
 *    datos en varios sectores leidos por la BIOS y por AHCI. Si algo no coincide, ese disco sigue por la BIOS.
 *  - La BIOS tiene su propio driver AHCI sobre el mismo puerto. En cada lectura se "presta" el puerto: se para, se
 *    guardan sus tablas (PxCLB/PxFB) y su estado, se ponen las nuestras, se lee, y se deja exactamente como estaba.
 *  - Sin interrupciones: se espera mirando PxCI, con tope de tiempo. Si algo falla, ese disco vuelve a la BIOS.
 * Las tablas y un bufer de 64 KB van en la cola del banco de la cache de disco (blk.c) o, sin cache, en un banco
 * propio de arriba; si eso queda sobre 4 GB, la controladora tiene que poder direcciones de 64 bits (CAP.S64A).
 * Solo 64 bits.
 */
#include "kernel.h"

#ifdef __x86_64__

#define HBA_CAP    0x00
#define HBA_GHC    0x04
#define HBA_PI     0x0C
#define P_CLB      0x00
#define P_CLBU     0x04
#define P_FB       0x08
#define P_FBU      0x0C
#define P_IS       0x10
#define P_IE       0x14
#define P_CMD      0x18
#define P_TFD      0x20
#define P_SIG      0x24
#define P_SSTS     0x28
#define P_SERR     0x30
#define P_CI       0x38

#define CMD_ST     (1u << 0)
#define CMD_FRE    (1u << 4)
#define CMD_FR     (1u << 14)
#define CMD_CR     (1u << 15)

#define MAXP       8

static volatile u8 *abar;
static int nports, port_no[MAXP];
static u64 port_sect[MAXP];
static u8 *mem;                                 /* 128 KB: tablas + bufer */
static u8 *bufer;                               /* 64 KB para el DMA */
static int listo;
char ahci_diag[200];

/* la traduccion de la imagen super (ver arriba); sup_drive = 0: no hay gancho, lba tal cual */
static u8 sup_drive;
static u32 sup_base, sup_part;
static void buscar_super(void)
{
    const volatile u16 *ivt;                                   /* INT 13h: desplazamiento, segmento */
    __asm__("" : "=r"(ivt) : "0"(0x4Cul));                     /* (para que GCC no lo trate como un puntero nulo) */
    const volatile u8 *h;
    sup_drive = 0;
    if (ivt[0] != 0) return;                                  /* el gancho se copia a SEG:0 */
    h = (const volatile u8 *)((unsigned long)ivt[1] << 4);
    if (h[21] != 'S' || h[22] != 'U' || h[23] != 'P') return;
    sup_base = *(const volatile u32 *)(h + 8);
    sup_part = *(const volatile u32 *)(h + 12);
    sup_drive = h[20];
}
static u64 real(struct blk *b, u64 lba)                       /* sector virtual de la BIOS -> sector del disco */
{
    if (!sup_drive || b->bios != sup_drive) return lba;
    return lba < 4096 ? sup_base + lba : sup_part + (lba - 4096);
}
static int cuantos(struct blk *b, u64 lba, int n)              /* que no cruce el 4096 en una sola orden */
{
    if (sup_drive && b->bios == sup_drive && lba < 4096 && lba + (u64)n > 4096) return (int)(4096 - lba);
    return n;
}                            /* por que no engancho (lo muestra DISCO) */
static char *dg_num(char *o, u64 v) { char t[24]; int k = 0; do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v); while (k) *o++ = t[--k]; return o; }
static char *dg_txt(char *o, const char *s) { while (*s) *o++ = *s++; return o; }
static u64 n_lect, n_fallos, n_escr;

static u32 rd32(int port, int reg) { return *(volatile u32 *)(abar + 0x100 + port * 0x80 + reg); }
static void wr32(int port, int reg, u32 v) { *(volatile u32 *)(abar + 0x100 + port * 0x80 + reg) = v; }

static int espera_limpio(int p, int reg, u32 bits, int us)   /* hasta que esos bits esten en 0 */
{
    while (us-- > 0) {
        if (!(rd32(p, reg) & bits)) return 0;
        inb(0x80);                              /* ~1 us */
    }
    return -1;
}

struct prestado { u32 cmd, clb, clbu, fb, fbu, ie; };

static int parar(int p)
{
    wr32(p, P_CMD, rd32(p, P_CMD) & ~CMD_ST);
    if (espera_limpio(p, P_CMD, CMD_CR, 500000)) return -1;
    wr32(p, P_CMD, rd32(p, P_CMD) & ~CMD_FRE);
    if (espera_limpio(p, P_CMD, CMD_FR, 500000)) return -1;
    return 0;
}

static int prestar(int p, struct prestado *s)
{
    u64 base = (u64)(unsigned long)mem;
    s->cmd = rd32(p, P_CMD); s->clb = rd32(p, P_CLB); s->clbu = rd32(p, P_CLBU);
    s->fb = rd32(p, P_FB); s->fbu = rd32(p, P_FBU); s->ie = rd32(p, P_IE);
    if (parar(p)) return -1;
    wr32(p, P_IE, 0);                           /* nada de interrupciones nuestras */
    wr32(p, P_CLB, (u32)base); wr32(p, P_CLBU, (u32)(base >> 32));
    wr32(p, P_FB, (u32)(base + 0x400)); wr32(p, P_FBU, (u32)((base + 0x400) >> 32));
    wr32(p, P_SERR, 0xFFFFFFFFu);
    wr32(p, P_IS, 0xFFFFFFFFu);
    wr32(p, P_CMD, rd32(p, P_CMD) | CMD_FRE);
    wr32(p, P_CMD, rd32(p, P_CMD) | CMD_ST);
    return 0;
}

static void devolver(int p, const struct prestado *s)
{
    parar(p);
    wr32(p, P_CLB, s->clb); wr32(p, P_CLBU, s->clbu);
    wr32(p, P_FB, s->fb); wr32(p, P_FBU, s->fbu);
    wr32(p, P_SERR, 0xFFFFFFFFu);
    wr32(p, P_IS, 0xFFFFFFFFu);
    wr32(p, P_IE, s->ie);
    if (s->cmd & CMD_FRE) wr32(p, P_CMD, rd32(p, P_CMD) | CMD_FRE);
    if (s->cmd & CMD_ST) wr32(p, P_CMD, rd32(p, P_CMD) | CMD_ST);
}

/* un comando ATA con datos entre el disco y el bufer: a la RAM (READ DMA EXT, IDENTIFY) o al disco (WRITE DMA EXT, 0x35);
 * bytes = 0: sin datos (FLUSH CACHE EXT, 0xEA). 0 = bien */
static int comando(int p, u8 cmd, u64 lba, u32 nsec, u32 bytes)
{
    struct prestado s;
    u32 *hdr = (u32 *)mem;                      /* cabecera de comando 0 */
    u8 *tabla = mem + 0x800;                    /* tabla de comando: FIS en 0, PRDT en 0x80 */
    u32 *prdt = (u32 *)(tabla + 0x80);
    u64 t = (u64)(unsigned long)tabla, b = (u64)(unsigned long)bufer;
    int r = -1, k;
    if (prestar(p, &s)) { devolver(p, &s); return -1; }
    memset(mem, 0, 0x400);
    memset(tabla, 0, 0x100);
    hdr[0] = 5 | (bytes ? 1u << 16 : 0) | (cmd == 0x35 ? 1u << 6 : 0);   /* FIS de 5 dobles palabras, 1 entrada PRDT, al disco? */
    hdr[1] = 0;
    hdr[2] = (u32)t; hdr[3] = (u32)(t >> 32);
    tabla[0] = 0x27;                            /* FIS H2D */
    tabla[1] = 0x80;                            /* es un comando */
    tabla[2] = cmd;
    tabla[4] = (u8)lba; tabla[5] = (u8)(lba >> 8); tabla[6] = (u8)(lba >> 16);
    tabla[7] = 0x40;                            /* LBA */
    tabla[8] = (u8)(lba >> 24); tabla[9] = (u8)(lba >> 32); tabla[10] = (u8)(lba >> 40);
    tabla[12] = (u8)nsec; tabla[13] = (u8)(nsec >> 8);
    prdt[0] = (u32)b; prdt[1] = (u32)(b >> 32); prdt[2] = 0; prdt[3] = bytes ? bytes - 1 : 0;
    if (!espera_limpio(p, P_TFD, 0x88, 1000000)) {   /* ni BSY ni DRQ */
        wr32(p, P_CI, 1);
        for (k = 0; k < (bytes ? 5000000 : 30000000); k++) {   /* hasta ~5 s (vaciar la cache puede tardar mas) */
            if (rd32(p, P_IS) & (1u << 30)) break;           /* error de archivo de tareas */
            if (!(rd32(p, P_CI) & 1)) { r = 0; break; }
            inb(0x80);
        }
        if (r == 0 && (rd32(p, P_TFD) & 0x21)) r = -1;       /* ERR o DF (fallo del disco) */
        if (r == 0 && cmd == 0x35 && ((volatile u32 *)mem)[1] != bytes) r = -1;   /* no se llevo todo */
    }
    devolver(p, &s);
    return r;
}

static int ahci_leer(struct blk *b, u64 lba, int n, void *buf)
{
    int p = (int)(long)b->priv;
    while (n > 0) {
        int c = cuantos(b, lba, n > 128 ? 128 : n);
        if (comando(p, 0x25, real(b, lba), (u32)c, (u32)c * 512)) {
            n_fallos++;
            return 1;
        }
        memcpy(buf, bufer, (size_t)c * 512);
        buf = (u8 *)buf + (size_t)c * 512;
        lba += (u64)c;
        n -= c;
        n_lect++;
    }
    return 0;
}

static int ahci_escribir(struct blk *b, u64 lba, int n, const void *buf)
{
    int p = (int)(long)b->priv;
    while (n > 0) {
        int c = cuantos(b, lba, n > 128 ? 128 : n);
        memcpy(bufer, buf, (size_t)c * 512);
        if (comando(p, 0x35, real(b, lba), (u32)c, (u32)c * 512)) {
            n_fallos++;
            return 1;
        }
        buf = (const u8 *)buf + (size_t)c * 512;
        lba += (u64)c;
        n -= c;
        n_escr++;
    }
    return 0;
}
int ahci_flush(struct blk *b)
{
    if (b->nat != ahci_leer) return 0;          /* por la BIOS no hay como pedirlo */
    return comando((int)(long)b->priv, 0xEA, 0, 0, 0) ? 1 : 0;
}

/* pasa las escrituras a AHCI (probar = 1: antes, la prueba de arriba). cfg = sector de la configuracion en el disco de
 * arranque. Devuelve cuantos discos escriben asi */
int ahci_escrituras(int probar, u32 cfg)
{
    static u8 era[512], x[512];
    int i, k, puestos = 0;
    for (i = 0; i < blk_count(); i++) {
        struct blk *b = blk_get(i);
        u64 s = b->boot ? cfg : 1;
        int mal = 0;
        if (b->nat != ahci_leer) continue;
        if (probar) {
            if (blk_read_bios(b, s, 1, era)) continue;
            memcpy(x, era, 512);
            if (b->boot) for (k = 32; k < 512; k++) x[k] ^= 0xA5;      /* (los primeros bytes son la configuracion) */
            mal = ahci_escribir(b, s, 1, x) || ahci_flush(b) || blk_read_bios(b, s, 1, bufer + 0x8000) || memcmp(bufer + 0x8000, x, 512);
            if (b->boot || mal) mal |= blk_write_bios(b, s, 1, era);
        }
        if (mal) continue;
        b->natw = ahci_escribir;
        puestos++;
    }
    return puestos;
}

static int buscar_puertos(void)
{
    int bus, dev, fn, i, nth;
    nports = 0;
    for (nth = 0; nth < 4 && !abar; nth++) {
        u32 bar, cmd;
        if (!pci_find(0x01, 0x06, 0x01, nth, &bus, &dev, &fn)) break;
        bar = pci_read32(bus, dev, fn, 0x24) & ~0xFu;
        if (!bar) continue;
        cmd = pci_read32(bus, dev, fn, 0x04);
        pci_write32(bus, dev, fn, 0x04, cmd | 0x6);          /* memoria + bus master */
        abar = (volatile u8 *)map_mmio(bar, 0x1100);
    }
    if (!abar) return 0;
    if (!(*(volatile u32 *)(abar + HBA_GHC) & (1u << 31))) return 0;   /* la BIOS no lo dejo en modo AHCI */
    {
        u32 pi = *(volatile u32 *)(abar + HBA_PI);
        for (i = 0; i < 32 && nports < MAXP; i++) {
            if (!(pi & (1u << i))) continue;
            if ((rd32(i, P_SSTS) & 0xF) != 3) continue;        /* nada conectado */
            if (rd32(i, P_SIG) != 0x00000101u) continue;      /* no es un disco ATA (CD = ATAPI) */
            port_no[nports++] = i;
        }
    }
    return nports;
}

static u64 identificar(int p)                    /* sectores del disco segun IDENTIFY (0 = fallo) */
{
    const u16 *w = (const u16 *)bufer;
    u64 s;
    if (comando(p, 0xEC, 0, 0, 512)) return 0;
    s = (u64)w[100] | (u64)w[101] << 16 | (u64)w[102] << 32 | (u64)w[103] << 48;
    if (!s) s = (u64)w[60] | (u64)w[61] << 16;               /* sin LBA48 */
    return s;
}

/* el mismo disco por los dos caminos? (sector 0, uno del medio y uno del final) */
static int mismo_disco(struct blk *b, int p, u8 *tmp)
{
    /* el 0 (MBR) no: con AHCI la BIOS lo da distinto. Con la super, el final virtual no existe: se prueba la zona del
     * sistema y el principio de la particion, que siempre tienen datos */
    u64 prueba[3] = { 1, 4096, 4096 + 64 };
    int k;
    char *o = ahci_diag;
    while (*o) o++;
    for (k = 0; k < 3; k++) {
        if (blk_read_bios(b, prueba[k], 1, tmp)) { dg_txt(o, " (FALLO LA BIOS)")[0] = 0; return 0; }
        if (comando(p, 0x25, real(b, prueba[k]), 1, 512)) { o = dg_txt(o, " (FALLO EL DMA EN LA PRUEBA "); o = dg_num(o, (u64)k); dg_txt(o, ")")[0] = 0; return 0; }
        if (memcmp(tmp, bufer, 512)) {
            static const char hx[] = "0123456789ABCDEF";
            int q;
            o = dg_txt(o, " (DISTINTOS EN ");
            o = dg_num(o, (u64)k);
            o = dg_txt(o, ": BIOS ");
            for (q = 0; q < 4; q++) { *o++ = hx[tmp[q] >> 4]; *o++ = hx[tmp[q] & 15]; }
            o = dg_txt(o, " AHCI ");
            for (q = 0; q < 4; q++) { *o++ = hx[bufer[q] >> 4]; *o++ = hx[bufer[q] & 15]; }
            for (q = 0; q < 512 && tmp[q] == bufer[q]; q++) { }
            o = dg_txt(o, " PRIMERA DIFERENCIA EN "); o = dg_num(o, (u64)q);
            if (q < 512) { o = dg_txt(o, ": "); *o++ = hx[tmp[q] >> 4]; *o++ = hx[tmp[q] & 15]; *o++ = '/'; *o++ = hx[bufer[q] >> 4]; *o++ = hx[bufer[q] & 15]; }
            o = dg_txt(o, " PRDBC ");
            o = dg_num(o, ((u32 *)mem)[1]);
            dg_txt(o, ")")[0] = 0;
            return 0;
        }
    }
    return 1;
}

/* DISCO AHCI: engancha los discos que coincidan. Devuelve cuantos */
int ahci_activar(u8 *zona)
{
    int i, j, puestos = 0;
    u8 tmp[512];
    if (listo) return -2;
    if (!zona) {                                /* sin cache de disco: un banco propio, de arriba */
        static u8 *propio;
        if (!propio) propio = (u8 *)(unsigned long)ram_alloc_alto(1, "AHCI");
        zona = propio;
    }
    if (!zona) return -1;
    mem = zona;                                 /* 128 KB: 0..0x7FF tablas, 0x800.. tabla de comando, 0x10000.. bufer */
    bufer = zona + 0x10000;
    ahci_diag[0] = 0;
    buscar_super();
    if (!buscar_puertos()) return -1;
    if ((u64)(unsigned long)zona + 0x20000 > 0x100000000ull && !(*(volatile u32 *)(abar + HBA_CAP) & (1u << 31))) {
        dg_txt(ahci_diag, "LA CONTROLADORA NO LLEGA ARRIBA DE 4 GB")[0] = 0;
        return -1;
    }
    for (j = 0; j < nports; j++) port_sect[j] = identificar(port_no[j]);
    {   char *o = ahci_diag;
        o = dg_txt(o, "PUERTOS "); o = dg_num(o, (u64)nports);
        if (nports) { o = dg_txt(o, ", IDENTIFY "); o = dg_num(o, port_sect[0]); }
        if (sup_drive) { o = dg_txt(o, ", IMAGEN SUPER (BASE "); o = dg_num(o, sup_base); o = dg_txt(o, ", PARTICION "); o = dg_num(o, sup_part); o = dg_txt(o, ")"); }
        for (i = 0; i < blk_count(); i++) { struct blk *b = blk_get(i); if (b && b->bios >= 0x80 && !b->ram) { o = dg_txt(o, ", BIOS "); o = dg_num(o, b->sectors); break; } }
        *o = 0; }
    for (i = 0; i < blk_count(); i++) {
        struct blk *b = blk_get(i);
        if (!b || b->ram || b->rd || b->bps != 512 || b->bios < 0x80) continue;
        for (j = 0; j < nports; j++) {
            if (!port_sect[j] || port_sect[j] != b->sectors) continue;
            if (!mismo_disco(b, port_no[j], tmp)) continue;
            b->priv = (void *)(long)port_no[j];
            b->nat = ahci_leer;
            port_sect[j] = 0;                   /* este puerto ya tiene dueno */
            puestos++;
            break;
        }
    }
    listo = 1;
    return puestos;
}

void ahci_apagar(void)
{
    int i;
    for (i = 0; i < blk_count(); i++) {
        struct blk *b = blk_get(i);
        if (b && b->nat == ahci_leer) { b->nat = 0; b->natw = 0; b->priv = 0; }
    }
    listo = 0;
}

/* discos con AHCI (-1 = apagado); v = { lecturas, escrituras, fallos, discos que tambien escriben } */
int ahci_estado(u64 *v)
{
    int i, n = 0;
    v[3] = 0;
    for (i = 0; i < blk_count(); i++) {
        struct blk *b = blk_get(i);
        if (b && b->nat == ahci_leer) { n++; v[3] += b->natw != 0; }
    }
    v[0] = n_lect; v[1] = n_escr; v[2] = n_fallos;
    return listo ? n : -1;
}

#endif
