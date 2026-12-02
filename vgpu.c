/* vgpu.c - driver de virtio-gpu (QEMU: -vga virtio o -device virtio-vga / virtio-gpu-pci): cualquier resolucion.
 *
 * Con VBE la BIOS solo ofrece unos cuantos modos (y QEMU los limita a lo que dice su EDID). virtio-gpu no es una tarjeta
 * de verdad: es un "buzon" con QEMU. Le pedimos un recurso 2D del tamano que queramos, le prestamos un pedazo de RAM
 * como imagen y le decimos que lo muestre (SET_SCANOUT). Desde ahi el framebuffer es RAM normal: el kernel, el
 * escritorio y los programas (DOOM, NetSurf, MPLAY...) siguen escribiendo en bootinfo->fb como siempre, y el reloj
 * (irq.c, cada 25 ms) le pide a QEMU que copie lo que cambio (TRANSFER_TO_HOST_2D + RESOURCE_FLUSH) sin esperar respuesta.
 * Lo que cambio lo avisan vga.c y fb.c (vgpu_dirty); los programas que pintan directo a pantalla completa (K->rawin)
 * y el hueco de video (K->overlay) mandan la imagen entera; y cada medio segundo va una copia entera por si acaso.
 *
 * virtio 1.0 "moderno" por PCI: las estructuras (comun, aviso, ISR, configuracion del dispositivo) se encuentran por las
 * capacidades PCI de tipo 0x09. Una sola cola (controlq), sin interrupciones: se revisa el anillo "used" a mano.
 * Solo 64 bits (el de 32 bits sigue con VBE).
 */
#include "kernel.h"
#include "kapi.h"

#ifdef __x86_64__

#define QN 16                                   /* entradas de la cola (sobra: a lo mas 4 a la vez) */
#define VG_MS 25                                /* ms entre cuadros (40 por segundo): cada uno es copiar TODA la imagen en QEMU */

struct vq_desc { u64 addr; u32 len; u16 flags, next; };
struct vq_avail { u16 flags, idx, ring[QN], used_event; };
struct vq_used_elem { u32 id, len; };
struct vq_used { u16 flags, idx; struct vq_used_elem ring[QN]; u16 avail_event; };

static struct vq_desc desc[QN] __attribute__((aligned(4096)));
static struct vq_avail avail __attribute__((aligned(4096)));
static struct vq_used used __attribute__((aligned(4096)));

struct hdr { u32 type, flags; u64 fence; u32 ctx; u8 ring, pad[3]; };
struct rect { u32 x, y, w, h; };
struct c_create { struct hdr h; u32 id, format, width, height; };
struct c_attach { struct hdr h; u32 id, n; u64 addr; u32 len, pad; };
struct c_scanout { struct hdr h; struct rect r; u32 scanout, id; };
struct c_flush { struct hdr h; struct rect r; u32 id, pad; };
struct c_xfer { struct hdr h; struct rect r; u64 off; u32 id, pad; };
struct c_unref { struct hdr h; u32 id, pad; };
struct r_info { struct hdr h; struct { struct rect r; u32 enabled, flags; } pm[16]; };

/* comandos: los del reloj (xfer/flush) y los de configurar (cmd) en lugares distintos */
static struct c_xfer t_xfer __attribute__((aligned(64)));
static struct c_flush t_flush __attribute__((aligned(64)));
static struct hdr t_resp[2] __attribute__((aligned(64)));
static union { struct c_create c; struct c_attach a; struct c_scanout s; struct c_flush f; struct c_xfer x; struct c_unref u; struct hdr h; } cmd
    __attribute__((aligned(64)));
static union { struct hdr h; struct r_info info; } resp __attribute__((aligned(64)));

#define T_GET_DISPLAY_INFO  0x0100
#define T_CREATE_2D         0x0101
#define T_UNREF             0x0102
#define T_SET_SCANOUT       0x0103
#define T_FLUSH             0x0104
#define T_XFER              0x0105
#define T_ATTACH            0x0106
#define T_DETACH            0x0107
#define R_OK_NODATA         0x1100
#define R_OK_INFO           0x1101
#define FMT_B8G8R8X8        2                   /* en memoria B,G,R,X: un u32 0x00RRGGBB, como el VBE de 32 bits */

static volatile u8 *common, *notify;
static u32 notify_mul;
static u16 notify_off;
static int found = -1;                          /* -1 sin buscar, 0 no hay, 1 listo */
static u16 avail_idx, used_seen;
static volatile int active;                     /* el reloj puede mandar cuadros */
static int busy_async;                          /* hay un xfer+flush que QEMU no ha terminado */
static u32 res_id, cur_w, cur_h;
static u64 bank;                                /* la RAM de la imagen (bancos de ram.c) */
static unsigned last_tick;
static int pref_w, pref_h;
static int dx0, dy0, dx1, dy1;                  /* lo que cambio (pixeles reales); dx1 <= dx0 = nada */
static unsigned last_full;
static int raw_full;                            /* un programa de pantalla completa (DOOM, NetSurf...) pinta directo */
#define FULL_MS 500                             /* por si alguien pinto sin avisar: una copia entera cada medio segundo */

static inline void mb(void) { __asm__ volatile("mfence" ::: "memory"); }

/* ---- PCI ---- */
static int pci_find_vgpu(int *b, int *d, int *f)
{
    int bb, dd, ff;
    for (bb = 0; bb < 8; bb++)
        for (dd = 0; dd < 32; dd++)
            for (ff = 0; ff < 8; ff++) {
                u32 id = pci_read32(bb, dd, ff, 0);
                if ((id & 0xFFFF) == 0xFFFF) { if (!ff) break; continue; }
                if (id == 0x10501AF4u) { *b = bb; *d = dd; *f = ff; return 1; }
                if (!ff && !(pci_read32(bb, dd, 0, 0x0C) & 0x800000)) break;   /* no es multifuncion */
            }
    return 0;
}

static u64 bar_addr(int b, int d, int f, int bar)
{
    u32 lo = pci_read32(b, d, f, 0x10 + bar * 4);
    u64 a = lo & ~0xFull;
    if (lo & 1) return 0;                       /* de puertos: no sirve */
    if (((lo >> 1) & 3) == 2) a |= (u64)pci_read32(b, d, f, 0x14 + bar * 4) << 32;
    return a;
}

/* ---- la cola ---- */
static void kick(void) { mb(); *(volatile u16 *)(notify + (u32)notify_off * notify_mul) = 0; }

static void put_chain(int d0, void *req, u32 rlen, void *rsp, u32 slen)
{
    desc[d0].addr = (u64)(unsigned long)req; desc[d0].len = rlen; desc[d0].flags = 1; desc[d0].next = (u16)(d0 + 1);
    desc[d0 + 1].addr = (u64)(unsigned long)rsp; desc[d0 + 1].len = slen; desc[d0 + 1].flags = 2; desc[d0 + 1].next = 0;
    avail.ring[avail_idx % QN] = (u16)d0;
    avail_idx++;
}

/* un comando y esperar su respuesta (solo con active = 0: el reloj no toca la cola) */
static int sync_cmd(u32 len, u32 rlen)
{
    unsigned t0;
    resp.h.type = 0;
    put_chain(4, &cmd, len, &resp, rlen);
    mb();
    avail.idx = avail_idx;
    kick();
    t0 = (unsigned)plat_ms_now();
    while ((u16)(*(volatile u16 *)&used.idx) != avail_idx)
        if ((unsigned)plat_ms_now() - t0 > 2000) return -1;
    used_seen = avail_idx;
    mb();
    return (int)resp.h.type;
}

static void hdr(struct hdr *h, u32 type) { memset(h, 0, sizeof *h); h->type = type; }

static int vgpu_init(void)
{
    int b, d, f, p, guard = 0;
    u64 bar[6] = { 0 };
    volatile u8 *c;
    if (found >= 0) return found;
    found = 0;
    if (!pci_find_vgpu(&b, &d, &f)) return 0;
    pci_write32(b, d, f, 0x04, (pci_read32(b, d, f, 0x04) & 0xFFFF) | 0x6);   /* memoria + bus master */
    if (!(pci_read32(b, d, f, 0x04) & 0x100000)) return 0;                      /* sin lista de capacidades */
    p = (int)(pci_read32(b, d, f, 0x34) & 0xFC);
    while (p && guard++ < 48) {
        u32 w0 = pci_read32(b, d, f, p), w1 = pci_read32(b, d, f, p + 4), off = pci_read32(b, d, f, p + 8);
        u32 len = pci_read32(b, d, f, p + 12);
        if ((w0 & 0xFF) == 0x09) {              /* capacidad de virtio */
            int type = (int)(w0 >> 24), bi = (int)(w1 & 0xFF);
            if (bi < 6 && (type == 1 || type == 2)) {
                volatile u8 *m;
                if (!bar[bi]) bar[bi] = bar_addr(b, d, f, bi);
                if (!bar[bi]) return 0;
                m = map_mmio(bar[bi] + off, len < 4096 ? 4096 : len);
                if (!m) return 0;
                if (type == 1) common = m;
                else { notify = m; notify_mul = pci_read32(b, d, f, p + 16); }
            }
        }
        p = (int)((w0 >> 8) & 0xFC);
    }
    if (!common || !notify) return 0;
    c = common;
    c[20] = 0;                                  /* reiniciar */
    while (c[20]) ;
    c[20] = 1; c[20] = 1 | 2;                   /* ACKNOWLEDGE | DRIVER */
    *(volatile u32 *)(c + 0) = 1;               /* caracteristicas 32..63 */
    if (!(*(volatile u32 *)(c + 4) & 1)) { c[20] = 0x80; return 0; }   /* sin VIRTIO_F_VERSION_1 */
    *(volatile u32 *)(c + 8) = 0; *(volatile u32 *)(c + 12) = 0;
    *(volatile u32 *)(c + 8) = 1; *(volatile u32 *)(c + 12) = 1;       /* solo VERSION_1 (nada de 3D, EDID...) */
    c[20] = 1 | 2 | 8;                          /* FEATURES_OK */
    if (!(c[20] & 8)) { c[20] = 0x80; return 0; }
    *(volatile u16 *)(c + 22) = 0;              /* cola 0 = controlq */
    if (*(volatile u16 *)(c + 24) < QN) { c[20] = 0x80; return 0; }
    *(volatile u16 *)(c + 24) = QN;
    *(volatile u16 *)(c + 26) = 0xFFFF;         /* sin MSI-X */
    memset(desc, 0, sizeof desc); memset(&avail, 0, sizeof avail); memset(&used, 0, sizeof used);
    avail.flags = 1;                            /* VIRTQ_AVAIL_F_NO_INTERRUPT: revisamos a mano */
    *(volatile u64 *)(c + 32) = (u64)(unsigned long)desc;
    *(volatile u64 *)(c + 40) = (u64)(unsigned long)&avail;
    *(volatile u64 *)(c + 48) = (u64)(unsigned long)&used;
    notify_off = *(volatile u16 *)(c + 30);
    *(volatile u16 *)(c + 28) = 1;              /* activar la cola */
    c[20] = 1 | 2 | 8 | 4;                      /* DRIVER_OK */
    avail_idx = used_seen = 0;
    found = 1;
    hdr(&cmd.h, T_GET_DISPLAY_INFO);            /* lo que pide la ventana de QEMU (para MONITOR AUTO) */
    if (sync_cmd(sizeof cmd.h, sizeof resp.info) == R_OK_INFO && resp.info.pm[0].r.w) {
        pref_w = (int)resp.info.pm[0].r.w;
        pref_h = (int)resp.info.pm[0].r.h;
    }
    return 1;
}

int vgpu_present(void) { return vgpu_init() > 0; }
int vgpu_active(void) { return active; }
void vgpu_pref(int *w, int *h) { *w = pref_w; *h = pref_h; }

/* el kernel avisa que pinto (vga.c, fb.c): solo eso se le manda a QEMU */
void vgpu_dirty(int x, int y, int w, int h)
{
    unsigned long fl;
    if (!active || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)cur_w) w = (int)cur_w - x;
    if (y + h > (int)cur_h) h = (int)cur_h - y;
    if (w <= 0 || h <= 0) return;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");   /* el reloj tambien los toca */
    if (dx1 <= dx0) { dx0 = x; dy0 = y; dx1 = x + w; dy1 = y + h; }
    else {
        if (x < dx0) dx0 = x;
        if (y < dy0) dy0 = y;
        if (x + w > dx1) dx1 = x + w;
        if (y + h > dy1) dy1 = y + h;
    }
    __asm__ volatile("push %0; popfq" :: "r"(fl) : "memory", "cc");
}

void vgpu_raw(int on) { raw_full = on; }

/* manda la imagen entera YA y espera a QEMU (pantalla de error: ahi no hay reloj que lo haga) */
void vgpu_flush_now(void)
{
    unsigned i;
    if (!active) return;
    for (i = 0; busy_async && *(volatile u16 *)&used.idx != avail_idx && i < 50000000u; i++) ;
    busy_async = 0;
    used_seen = avail_idx;
    t_xfer.h.type = T_XFER; t_xfer.r.x = 0; t_xfer.r.y = 0; t_xfer.r.w = cur_w; t_xfer.r.h = cur_h; t_xfer.off = 0; t_xfer.id = res_id;
    t_flush.h.type = T_FLUSH; t_flush.r = t_xfer.r; t_flush.id = res_id;
    put_chain(0, &t_xfer, sizeof t_xfer, &t_resp[0], sizeof t_resp[0]);
    put_chain(2, &t_flush, sizeof t_flush, &t_resp[1], sizeof t_resp[1]);
    mb();
    avail.idx = avail_idx;
    kick();
    for (i = 0; *(volatile u16 *)&used.idx != avail_idx && i < 50000000u; i++) ;
    used_seen = avail_idx;
}

/* lo llama el reloj cada milisegundo: hasta 40 cuadros por segundo, solo con lo que cambio y sin esperar a QEMU */
void vgpu_tick(void)
{
    unsigned t;
    struct rect r;
    if (!active) return;
    if (busy_async) {
        if (*(volatile u16 *)&used.idx != avail_idx) return;      /* QEMU sigue con el anterior */
        used_seen = avail_idx;
        busy_async = 0;
    }
    t = (unsigned)plat_ms_now();
    if (t - last_tick < VG_MS) return;
    last_tick = t;
    if (raw_full || t - last_full >= FULL_MS) {
        r.x = 0; r.y = 0; r.w = cur_w; r.h = cur_h;
        last_full = t;
        dx0 = dy0 = dx1 = dy1 = 0;
    } else {
        if (dx1 <= dx0) return;                 /* nada nuevo: QEMU no hace nada */
        r.x = (u32)dx0; r.y = (u32)dy0; r.w = (u32)(dx1 - dx0); r.h = (u32)(dy1 - dy0);
        dx0 = dy0 = dx1 = dy1 = 0;
    }
    t_xfer.h.type = T_XFER; t_xfer.r = r; t_xfer.off = (u64)r.y * cur_w * 4 + (u64)r.x * 4; t_xfer.id = res_id;
    t_flush.h.type = T_FLUSH; t_flush.r = t_xfer.r; t_flush.id = res_id;
    put_chain(0, &t_xfer, sizeof t_xfer, &t_resp[0], sizeof t_resp[0]);
    put_chain(2, &t_flush, sizeof t_flush, &t_resp[1], sizeof t_resp[1]);
    mb();
    avail.idx = avail_idx;
    kick();
    busy_async = 1;
}

/* cambia a w x h (32 bits). 0 = bien; -1 no hay virtio-gpu; -2 sin RAM; -3 QEMU no quiso */
int vgpu_set_mode(int w, int h)
{
    struct bootinfo *bi = (struct bootinfo *)0x6000;
    u64 bytes = (u64)w * h * 4, nb;
    u32 old = res_id;
    unsigned t0;
    if (w < 320 || h < 200 || w > 8192 || h > 8192 || w * 4 > 65535) return -3;
    if (vgpu_init() <= 0) return -1;
    active = 0;
    t0 = (unsigned)plat_ms_now();
    while (busy_async && *(volatile u16 *)&used.idx != avail_idx && (unsigned)plat_ms_now() - t0 < 500) ;
    busy_async = 0;
    used_seen = avail_idx;
    nb = (bytes + 0x1FFFFFFull) / 0x2000000ull;
    {
        u64 nbk = ram_api(RAM_ALLOC, 0, (unsigned)nb, "VIDEO");
        if (!nbk || nbk + bytes > 0x100000000ull) { if (nbk) ram_api(RAM_FREE, nbk, 0, 0); if (res_id) active = 1; return -2; }
        memset((void *)(unsigned long)nbk, 0, (unsigned long)bytes);
        res_id = old == 1 ? 2 : 1;
        hdr(&cmd.h, T_CREATE_2D); cmd.c.id = res_id; cmd.c.format = FMT_B8G8R8X8; cmd.c.width = (u32)w; cmd.c.height = (u32)h;
        if (sync_cmd(sizeof cmd.c, sizeof resp.h) != R_OK_NODATA) { ram_api(RAM_FREE, nbk, 0, 0); res_id = old; if (old) active = 1; return -3; }
        hdr(&cmd.h, T_ATTACH); cmd.a.id = res_id; cmd.a.n = 1; cmd.a.addr = nbk; cmd.a.len = (u32)bytes; cmd.a.pad = 0;
        sync_cmd(sizeof cmd.a, sizeof resp.h);
        hdr(&cmd.h, T_SET_SCANOUT); cmd.s.r.x = 0; cmd.s.r.y = 0; cmd.s.r.w = (u32)w; cmd.s.r.h = (u32)h; cmd.s.scanout = 0; cmd.s.id = res_id;
        if (sync_cmd(sizeof cmd.s, sizeof resp.h) != R_OK_NODATA) {
            hdr(&cmd.h, T_UNREF); cmd.u.id = res_id; sync_cmd(sizeof cmd.u, sizeof resp.h);
            ram_api(RAM_FREE, nbk, 0, 0); res_id = old; if (old) active = 1; return -3;
        }
        if (old) {                              /* la imagen anterior ya no se ve: soltarla */
            hdr(&cmd.h, T_DETACH); cmd.u.id = old; sync_cmd(sizeof cmd.u, sizeof resp.h);
            hdr(&cmd.h, T_UNREF); cmd.u.id = old; sync_cmd(sizeof cmd.u, sizeof resp.h);
            ram_api(RAM_FREE, bank, 0, 0);
        }
        bank = nbk;
    }
    cur_w = (u32)w; cur_h = (u32)h;
    bi->w = (u16)w; bi->h = (u16)h; bi->pitch = (u16)(w * 4); bi->bpp = 32; bi->gfx = 1; bi->fb = (u32)bank;
    bi->rs = 8; bi->rp = 16; bi->gs = 8; bi->gp = 8; bi->bs = 8; bi->bp = 0;
    last_tick = 0;
    last_full = 0;
    dx0 = dy0 = dx1 = dy1 = 0;
    active = 1;
    return 0;
}

#else   /* 32 bits: sin virtio-gpu */
int vgpu_present(void) { return 0; }
int vgpu_active(void) { return 0; }
void vgpu_pref(int *w, int *h) { *w = *h = 0; }
void vgpu_tick(void) { }
void vgpu_dirty(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
void vgpu_raw(int on) { (void)on; }
void vgpu_flush_now(void) { }
int vgpu_set_mode(int w, int h) { (void)w; (void)h; return -1; }
#endif
