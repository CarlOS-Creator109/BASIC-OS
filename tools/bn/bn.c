/* bn.c - BN.BIN (BOS NET): pila de red propia de BASIC-OS, en C puro (sin iPXE).
 *
 * Driver de la tarjeta Intel e1000 (la de QEMU, 8086:100E) + Ethernet, ARP, IPv4, UDP, ICMP, DHCP, DNS, TCP y HTTP.
 * Es un modulo PCBM normal enlazado a 0x4000000 (como DOOM.BIN); recibe el kapi del kernel y hace todo a mano:
 * escanea PCI, mapea el BAR con K->map_mmio, pone los anillos de descriptores en un banco de RAM (K->ram) y sondea
 * (el kernel no usa las interrupciones de la tarjeta).
 *
 * BN ya hace TLS 1.3 propio. iPXE (NET.BIN / NET.APP) queda solo como RESERVA dentro de BNM: si BN no da
 * servicio, BNM pasa la peticion a iPXE; si tampoco, da "SIN CONEXION". PKG y FORO solo hablan con BNM.
 *
 * Uso desde BASIC:
 *   BN                o  BN "dhcp"          pide IP por DHCP y la muestra
 *   BN "mac"                                enciende la tarjeta y muestra su MAC
 *   BN "ping 10.0.2.2"                      DHCP y luego ping (ICMP)
 *   BN "dns ejemplo.com"                    DHCP y resuelve el nombre a IP
 *   BN "confiar miserver.local"             acepta el certificado de un servidor tuyo; BN "olvidar miserver.local"
 *   BN "get http://10.0.2.2:8080/hola.txt"  DHCP, baja la pagina por HTTP y la muestra
 */
#include "bnraw.h"
#include "kapi.h"
#include "mod_head.h"
#include "tls.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);
int memcmp(const void *a, const void *b, unsigned long n);

static const struct kapi *K;

/* esperando paquetes: en la tarea 0 (consola/escritorio) se atiende el teclado (ESC corta); en otra tarea (NetSurf en su
 * ventana) solo se cede la CPU: K->poll ahi correria el escritorio dentro de esa tarea y se comeria sus teclas */
static int esperar(void)
{
    if (K->ver >= 8 && K->task && K->task(TASK_SELF, 0, 0, 0) > 0) {
        K->task(TASK_YIELD, 0, 0, 0);
        return 0;
    }
    return K->poll();
}

/* ---------------- puertos (ring 0) ---------------- */
static inline void outl(u16 p, u32 v) { __asm__ volatile("outl %0,%1" : : "a"(v), "Nd"(p)); }
static inline u32  inl(u16 p)  { u32 r; __asm__ volatile("inl %1,%0" : "=a"(r) : "Nd"(p)); return r; }

/* ---------------- texto ---------------- */
static int quiet;                        /* modo raw: un programa grafico tiene la pantalla */
static void pr(const char *s) { if (!quiet) K->print(s); }
static void prd(u32 v)
{
    char b[12]; int i = 11; b[i] = 0;
    if (!v) b[--i] = '0';
    while (v) { b[--i] = (char)('0' + v % 10); v /= 10; }
    pr(b + i);
}
static void prip(u32 ip)        /* ip en orden de red (big-endian en memoria) */
{
    prd(ip & 0xFF); pr("."); prd((ip >> 8) & 0xFF); pr(".");
    prd((ip >> 16) & 0xFF); pr("."); prd((ip >> 24) & 0xFF);
}
static void prmac(const u8 *m)
{
    static const char *hex = "0123456789ABCDEF";
    char b[18]; int i, j = 0;
    for (i = 0; i < 6; i++) {
        b[j++] = hex[m[i] >> 4]; b[j++] = hex[m[i] & 15];
        if (i < 5) b[j++] = ':';
    }
    b[j] = 0; pr(b);
}
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int ieq(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) { a++; b++; }
    return lower(*a) == lower(*b);
}
static int istarts(const char *a, const char *b)
{
    while (*b) { if (lower(*a) != lower(*b)) return 0; a++; b++; }
    return 1;
}

/* ---------------- byte-swap ---------------- */
static void wrbe16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void wrbe32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u16 rd16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static u32 rd32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* ================================================================= e1000 ============ */
#define REG_CTRL   0x0000
#define REG_STATUS 0x0008
#define REG_EERD   0x0014
#define REG_ICR    0x00C0
#define REG_IMC    0x00D8
#define REG_RCTL   0x0100
#define REG_TCTL   0x0400
#define REG_TIPG   0x0410
#define REG_RDBAL  0x2800
#define REG_RDBAH  0x2804
#define REG_RDLEN  0x2808
#define REG_RDH    0x2810
#define REG_RDT    0x2818
#define REG_TDBAL  0x3800
#define REG_TDBAH  0x3804
#define REG_TDLEN  0x3808
#define REG_TDH    0x3810
#define REG_TDT    0x3818
#define REG_MTA    0x5200
#define REG_RAL0   0x5400
#define REG_RAH0   0x5404

/* 256 descriptores (la tabla de 0x1000 da justo para 256). Con 32, la ventana de 64240 bytes que anunciamos son ~44
 * segmentos: mientras BN cedia la CPU (NetSurf en su ventana) el servidor mandaba la ventana entera, el anillo se llenaba
 * a los 32, el resto se tiraba y lo que seguia llegaba fuera de orden. El servidor esperaba su RTO (200 ms o mas) cada
 * vez: ~70 KB/s aun en red local. Con 256 caben ~370 KB, mas que cualquier ventana. */
#define NRX 256
#define NTX 8
#define RXBUF 2048

struct rxd { volatile u64 addr; volatile u16 len; volatile u16 csum; volatile u8 status; volatile u8 err; volatile u16 sp; };
struct txd { volatile u64 addr; volatile u16 len; volatile u8 cso; volatile u8 cmd; volatile u8 status; volatile u8 css; volatile u16 sp; };

static volatile u8 *mmio;
static struct rxd *rxr;
static struct txd *txr;
static u8 *rxbuf;
static u8 *txbuf;
static u8 *httpbuf;                     /* cuerpo de la respuesta HTTP, en el banco */
#define HTTPMAX (34u * 1024 * 1024)      /* 32 MB de video del hub + cabeceras; el buffer va en el banco 2 de BN (64 MB) */
static u32 rx_tail, tx_tail;
static u8  mac[6];           /* la que usamos (con la firma IMBOS) */
static u8  real_mac[6];      /* la que trae la tarjeta */
static u64 net_bank;

/* firma secreta IMBOS ("soy BOS"): se mezcla (XOR) con la MAC real, no se ve a simple vista; la tarjeta manda con ella */
static void imbos_mac(void)
{
    static const char sig[6] = { 'I','M','B','O','S', 'I'^'M'^'B'^'O'^'S' };
    int i;
    for (i = 0; i < 6; i++) real_mac[i] = mac[i];
    for (i = 0; i < 6; i++) mac[i] ^= (u8)sig[i];
    mac[0] = (u8)((mac[0] | 0x02) & ~0x01);     /* unicast + administrada localmente (MAC valida) */
}

static u32 rr(u32 r) { return *(volatile u32 *)(mmio + r); }
static void wr(u32 r, u32 v) { *(volatile u32 *)(mmio + r) = v; }

static int eeprom(u32 word, u16 *out)
{
    u32 v; int t;
    wr(REG_EERD, (word << 8) | 1);
    for (t = 0; t < 10000; t++) { v = rr(REG_EERD); if (v & 0x10) { *out = (u16)(v >> 16); return 0; } }
    return 1;
}

static int nic_init(void)
{
    int bus, dev, found = 0;
    u32 bar = 0, i; u16 w;

    for (bus = 0; bus < 256 && !found; bus++)
        for (dev = 0; dev < 32; dev++) {
            u32 a = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11);
            outl(0xCF8, a);
            u32 id = inl(0xCFC);
            if ((id & 0xFFFF) != 0x8086) continue;
            u16 d = (u16)(id >> 16);
            if (d == 0x100E || d == 0x100F || d == 0x1010 || d == 0x1026 || d == 0x10D3 ||
                d == 0x153A || d == 0x10EA || d == 0x1502) {
                outl(0xCF8, a | 0x04);
                u32 cmd = inl(0xCFC);
                outl(0xCF8, a | 0x04); outl(0xCFC, (cmd & 0xFFFF0000u) | cmd | 0x06);
                outl(0xCF8, a | 0x10);
                bar = inl(0xCFC) & 0xFFFFFFF0u;
                found = 1; break;
            }
        }
    if (!found) { pr("BN: no encuentro una tarjeta e1000 (en QEMU usa -nic user,model=e1000)\n"); return 1; }

    mmio = (volatile u8 *)K->map_mmio(bar, 0x20000);
    if (!mmio) { pr("BN: no pude mapear el BAR de la tarjeta\n"); return 1; }

    net_bank = K->ram(RAM_ALLOC, 0, 2, "BN");    /* 2 bancos: tarjeta + hasta 34 MB de respuesta */
    if (!net_bank || net_bank + 0x4000000ull > 0x40000000ull) {
        if (net_bank) K->ram(RAM_FREE, net_bank, 0, 0);
        pr("BN: sin banco de RAM utilizable para DMA (prueba con menos de 1 GB)\n");
        return 1;
    }
    rxr   = (struct rxd *)(unsigned long)net_bank;
    txr   = (struct txd *)(unsigned long)(net_bank + 0x1000);
    rxbuf = (u8 *)(unsigned long)(net_bank + 0x2000);
    txbuf = (u8 *)(unsigned long)(net_bank + 0x2000 + (u64)NRX * RXBUF);
    httpbuf = (u8 *)(unsigned long)(net_bank + 0x200000);

    wr(REG_IMC, 0xFFFFFFFFu);
    wr(REG_CTRL, rr(REG_CTRL) | 0x04000000u);
    for (i = 0; i < 100000; i++) if (!(rr(REG_CTRL) & 0x04000000u)) break;
    wr(REG_IMC, 0xFFFFFFFFu);
    (void)rr(REG_ICR);
    wr(REG_CTRL, (rr(REG_CTRL) | 0x41) & ~0x80u);

    {
        /* la MAC de fabrica sale de la EEPROM: el registro RAL/RAH puede tener ya la IMBOS de una vez anterior */
        int ok = 1;
        for (i = 0; i < 3 && ok; i++) { if (eeprom(i, &w)) ok = 0; else { mac[2*i] = (u8)w; mac[2*i+1] = (u8)(w >> 8); } }
        if (!ok) {
            u32 ral = rr(REG_RAL0), rah = rr(REG_RAH0);
            if (!ral && !(rah & 0xFFFF)) { pr("BN: no pude leer la MAC\n"); return 1; }
            mac[0] = (u8)ral; mac[1] = (u8)(ral >> 8); mac[2] = (u8)(ral >> 16); mac[3] = (u8)(ral >> 24);
            mac[4] = (u8)rah; mac[5] = (u8)(rah >> 8);
        }
        imbos_mac();                                /* firma secreta: soy BOS */
        wr(REG_RAL0, (u32)mac[0] | mac[1] << 8 | mac[2] << 16 | (u32)mac[3] << 24);
        wr(REG_RAH0, (u32)mac[4] | mac[5] << 8 | 0x80000000u);
    }
    for (i = 0; i < 128; i++) wr(REG_MTA + i * 4, 0);

    for (i = 0; i < NRX; i++) { rxr[i].addr = net_bank + 0x2000 + (u64)i * RXBUF; rxr[i].status = 0; }
    wr(REG_RDBAL, (u32)net_bank); wr(REG_RDBAH, (u32)(net_bank >> 32));
    wr(REG_RDLEN, NRX * 16); wr(REG_RDH, 0); wr(REG_RDT, NRX - 1);
    rx_tail = 0;
    wr(REG_RCTL, 0x2 | 0x8000 | 0x04000000u);

    for (i = 0; i < NTX; i++) { txr[i].addr = 0; txr[i].status = 1; txr[i].cmd = 0; }
    wr(REG_TDBAL, (u32)(net_bank + 0x1000)); wr(REG_TDBAH, (u32)((net_bank + 0x1000) >> 32));
    wr(REG_TDLEN, NTX * 16); wr(REG_TDH, 0); wr(REG_TDT, 0);
    tx_tail = 0;
    wr(REG_TIPG, 10 | (10 << 10) | (10 << 20));
    wr(REG_TCTL, 0x2 | 0x8 | (0x0F << 4) | (0x40 << 12));
    {   u32 t0 = K->ms();                            /* esperar el enlace (tras el reset tarda un poco) */
        while (!(rr(0x0008) & 0x2) && K->ms() - t0 < 3000) K->sleep(10); }
    return 0;
}

/* ---- tarjeta persistente (modo raw): el estado vive en el banco, en NICST ---- */
#define NICST_OFF   0x100000u
#define NICST_MAGIC 0x54534E42u                      /* 'BNST' */

/* Cache entre llamadas en modo raw (NetSurf): el banco de la tarjeta sobrevive de una peticion a la siguiente, asi que
 * guardamos ahi lo que antes se repetia por CADA imagen de una pagina: la consulta DNS (un viaje de ida y vuelta mas) y
 * ROOTS.DER (129 KB leidos del disco en codigo del kernel, que no se interrumpe: el escritorio se paraba mientras).
 * Solo se usa con un banco que viene de la llamada anterior; con uno nuevo se borra. Sin raw (consola) no hay cache. */
#define BNC_OFF    0x101000u
#define BNC_ROOTS  0x110000u                         /* hasta 256 KB: termina en 0x150000, antes de httpbuf (0x200000) */
#define BNC_MAGIC  0x48434E42u                       /* 'BNCH' */
#define BNC_NDNS   32
#define BNC_DNSTTL 300000u                           /* 5 minutos */
struct bncache {
    u32 magic, rootlen, rootn, roottrunc, dnext;
    struct { char host[60]; u32 ip, t; } dns[BNC_NDNS];
};
static struct bncache *bc;                           /* 0 = sin cache (consola, o banco nuevo aun sin preparar) */
static void bc_use(int nuevo)
{
    bc = (struct bncache *)(unsigned long)(net_bank + BNC_OFF);
    if (nuevo || bc->magic != BNC_MAGIC) { memset(bc, 0, sizeof *bc); bc->magic = BNC_MAGIC; }
}
struct nicst { u32 magic, rx_tail, tx_tail, spare; u8 mac[6], real_mac[6]; };

static int nic_find(void)
{
    int bus, dev;
    for (bus = 0; bus < 256; bus++)
        for (dev = 0; dev < 32; dev++) {
            u32 a = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11), id;
            outl(0xCF8, a);
            id = inl(0xCFC);
            if ((id & 0xFFFF) != 0x8086) continue;
            {   u16 d = (u16)(id >> 16);
                if (d == 0x100E || d == 0x100F || d == 0x1010 || d == 0x1026 || d == 0x10D3 ||
                    d == 0x153A || d == 0x10EA || d == 0x1502) {
                    u32 bar;
                    outl(0xCF8, a | 0x10);
                    bar = inl(0xCFC) & 0xFFFFFFF0u;
                    mmio = (volatile u8 *)K->map_mmio(bar, 0x20000);
                    return mmio ? 0 : 1;
                } }
        }
    return 1;
}

/* sigue con la tarjeta tal como la dejo la llamada anterior, si de verdad sigue asi. 0 = lo logro */
static int nic_resume(u64 bank)
{
    struct nicst *st = (struct nicst *)(unsigned long)(bank + NICST_OFF);
    if (!bank || st->magic != NICST_MAGIC || nic_find()) return 1;
    if (rr(REG_RDBAL) != (u32)bank || !(rr(REG_RCTL) & 2) || !(rr(REG_TCTL) & 2)) return 1;   /* otro la reinicio */
    net_bank = bank;
    rxr   = (struct rxd *)(unsigned long)net_bank;
    txr   = (struct txd *)(unsigned long)(net_bank + 0x1000);
    rxbuf = (u8 *)(unsigned long)(net_bank + 0x2000);
    txbuf = (u8 *)(unsigned long)(net_bank + 0x2000 + (u64)NRX * RXBUF);
    httpbuf = (u8 *)(unsigned long)(net_bank + 0x200000);
    rx_tail = st->rx_tail; tx_tail = st->tx_tail;
    memcpy(mac, st->mac, 6); memcpy(real_mac, st->real_mac, 6);
    return 0;
}

static void nic_save(void)
{
    struct nicst *st = (struct nicst *)(unsigned long)(net_bank + NICST_OFF);
    st->magic = NICST_MAGIC; st->rx_tail = rx_tail; st->tx_tail = tx_tail;
    memcpy(st->mac, mac, 6); memcpy(st->real_mac, real_mac, 6);
}

static void nic_stop(void)                           /* que la tarjeta deje de escribir en el banco */
{
    struct nicst *st = (struct nicst *)(unsigned long)(net_bank + NICST_OFF);
    wr(REG_RCTL, 0); wr(REG_TCTL, 0);
    st->magic = 0;
}

/* Soltar el banco de la tarjeta: ANTES hay que pararla. Si no, el e1000 sigue escribiendo por DMA (descriptores y
 * paquetes que llegan) en un banco que el kernel ya le dio a otro: PKG bajaba NETSURF.PKG por BNM, soltaba el banco con
 * la tarjeta andando, binload se lo daba a NetSurf y los descriptores le pisaban el codigo (EXCEPCION 6/14 al abrirlo).
 * Con 32 descriptores solo caian 512 bytes y casi no se notaba; con 256 son los primeros 4 KB. */
static void net_free(void)
{
    if (!net_bank) return;
    nic_stop();
    K->ram(RAM_FREE, net_bank, 0, 0);
    net_bank = 0;
}

static void nic_send(const u8 *data, u32 len)
{
    struct txd *d = &txr[tx_tail];
    int t;
    if (len > RXBUF) len = RXBUF;
    memcpy(txbuf, data, len);
    d->addr = net_bank + 0x2000 + (u64)NRX * RXBUF;
    d->len = (u16)len; d->cso = 0; d->css = 0; d->sp = 0; d->status = 0;
    d->cmd = 0x1 | 0x2 | 0x8;
    __asm__ volatile("" ::: "memory");
    tx_tail = (tx_tail + 1) % NTX;
    wr(REG_TDT, tx_tail);
    for (t = 0; t < 2000000; t++) if (d->status & 0x0F) break;
}
static u8 *nic_recv(u32 *len)
{
    struct rxd *d = &rxr[rx_tail];
    if (!(d->status & 0x1)) return 0;
    *len = d->len;
    return rxbuf + (u64)rx_tail * RXBUF;
}
static void nic_recv_done(void)
{
    rxr[rx_tail].status = 0;
    wr(REG_RDT, rx_tail);
    rx_tail = (rx_tail + 1) % NRX;
}

/* ================================================================= pila IP ============ */
static const u8 bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static u32 my_ip, my_mask, my_gw, my_dns;
static u8  gw_mac[6];
static int gw_known;
static u16 ip_id = 1;
static u8  frame[RXBUF];

static u16 cksum(const u8 *p, int n, u32 start)
{
    u32 s = start; int i;
    for (i = 0; i + 1 < n; i += 2) s += (u32)p[i] << 8 | p[i + 1];
    if (i < n) s += (u32)p[i] << 8;
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (u16)~s;
}
static int eth_start(const u8 *dst, u16 type)
{
    memcpy(frame, dst, 6); memcpy(frame + 6, mac, 6); wrbe16(frame + 12, type);
    return 14;
}

/* ---- ARP ---- */
static u32 pend_arp_ip; static u8 pend_arp_mac[6]; static int pend_arp_ok;
static void arp_send(u16 op, const u8 *tha, u32 tpa, const u8 *dst)
{
    int o = eth_start(dst, 0x0806);
    u8 *a = frame + o;
    wrbe16(a + 0, 1); wrbe16(a + 2, 0x0800); a[4] = 6; a[5] = 4; wrbe16(a + 6, op);
    memcpy(a + 8, mac, 6); memcpy(a + 14, &my_ip, 4);
    memcpy(a + 18, tha, 6); memcpy(a + 24, &tpa, 4);
    nic_send(frame, o + 28);
}
/* contesta ARPs por nuestra IP y guarda la respuesta que esperamos */
static void arp_see(u8 *p, u32 n)
{
    u8 *a = p + 14; u16 op; u32 spa;
    if (n < 42) return;
    op = rd16(a + 6); memcpy(&spa, a + 14, 4);
    if (op == 2 && pend_arp_ip && spa == pend_arp_ip) { memcpy(pend_arp_mac, a + 8, 6); pend_arp_ok = 1; }
    else if (op == 1) { u32 tpa; memcpy(&tpa, a + 24, 4); if (my_ip && tpa == my_ip) arp_send(2, a + 8, spa, a + 8); }
}
static int arp_resolve(u32 ip, u8 *out)
{
    int try_; u32 t0;
    pend_arp_ip = ip; pend_arp_ok = 0;
    for (try_ = 0; try_ < 4; try_++) {
        arp_send(1, bcast, ip, bcast);
        t0 = K->ms();
        while (K->ms() - t0 < 300) {
            u32 n; u8 *p = nic_recv(&n);
            if (!p) { if (esperar() == 27) return 1; continue; }
            if (n >= 14 && rd16(p + 12) == 0x0806) arp_see(p, n);
            nic_recv_done();
            if (pend_arp_ok) { memcpy(out, pend_arp_mac, 6); pend_arp_ip = 0; return 0; }
        }
    }
    pend_arp_ip = 0; return 1;
}

/* ---- IPv4 ---- */
static int send_ip(u32 dst, u8 proto, const u8 *payload, int plen)
{
    u8 nh[6]; u8 *ip;
    u32 route = ((dst ^ my_ip) & my_mask) ? my_gw : dst;
    if (route == my_gw && gw_known) memcpy(nh, gw_mac, 6);
    else if (arp_resolve(route, nh)) { pr("BN: no pude resolver "); prip(route); pr(" (ARP)\n"); return 1; }
    else if (route == my_gw) { memcpy(gw_mac, nh, 6); gw_known = 1; }

    int o = eth_start(nh, 0x0800);
    ip = frame + o;
    memset(ip, 0, 20);
    ip[0] = 0x45; wrbe16(ip + 2, (u16)(20 + plen));
    ip[4] = (u8)(ip_id >> 8); ip[5] = (u8)ip_id; ip_id++;
    ip[8] = 64; ip[9] = proto;
    memcpy(ip + 12, &my_ip, 4); memcpy(ip + 16, &dst, 4);
    { u16 c = cksum(ip, 20, 0); ip[10] = (u8)(c >> 8); ip[11] = (u8)c; }
    memcpy(ip + 20, payload, plen);
    nic_send(frame, o + 20 + plen);
    return 0;
}

/* ================================================================= ICMP ping ============ */
static int do_ping(u32 ip)
{
    u8 pkt[64]; int s, got = 0;
    pr("PING "); prip(ip); pr(":\n");
    for (s = 0; s < 4; s++) {
        u32 t0, n; int ok = 0;
        memset(pkt, 0, sizeof pkt);
        pkt[0] = 8; pkt[4] = 0x13; pkt[5] = 0x37; pkt[7] = (u8)s;
        for (int i = 8; i < 40; i++) pkt[i] = (u8)('a' + (i & 15));
        { u16 c = cksum(pkt, 40, 0); pkt[2] = (u8)(c >> 8); pkt[3] = (u8)c; }
        t0 = K->ms();
        if (send_ip(ip, 1, pkt, 40)) return 1;
        while (K->ms() - t0 < 1000 && !ok) {
            u8 *p = nic_recv(&n);
            if (!p) { if (esperar() == 27) return 1; continue; }
            if (n >= 14 && rd16(p + 12) == 0x0806) arp_see(p, n);
            else if (n >= 34 && rd16(p + 12) == 0x0800) {
                u8 *iph = p + 14; int ihl = (iph[0] & 0xF) * 4;
                if (iph[9] == 1 && iph[ihl] == 0) ok = 1;
            }
            nic_recv_done();
        }
        if (ok) { pr("  respuesta de "); prip(ip); pr("  "); prd(K->ms() - t0); pr(" ms\n"); got++; }
        else pr("  sin respuesta\n");
        K->sleep(300);
    }
    prd(got); pr(" de 4 respondieron\n");
    return got ? 0 : 1;
}

/* ================================================================= UDP + DHCP ============ */
/* manda un UDP unicast; devuelve 0 si pudo enviar */
static int udp_send(u32 dst, u16 sport, u16 dport, const u8 *data, int n)
{
    static u8 seg[1500];
    wrbe16(seg + 0, sport); wrbe16(seg + 2, dport); wrbe16(seg + 4, (u16)(8 + n)); seg[6] = 0; seg[7] = 0;
    memcpy(seg + 8, data, n);
    /* checksum UDP (opcional en IPv4, lo dejamos en 0) */
    return send_ip(dst, 17, seg, 8 + n);
}
/* espera un UDP a nuestro puerto; devuelve puntero al payload y *len, o 0 si vence */
static u8 *udp_wait(u16 to_port, u32 ms, u32 *len)
{
    u32 t0 = K->ms();
    while (K->ms() - t0 < ms) {
        u32 n; u8 *p = nic_recv(&n);
        if (!p) { if (esperar() == 27) return 0; continue; }
        if (n >= 14 && rd16(p + 12) == 0x0806) { arp_see(p, n); nic_recv_done(); continue; }
        if (n >= 14 + 20 + 8 && rd16(p + 12) == 0x0800) {
            u8 *iph = p + 14; int ihl = (iph[0] & 0xF) * 4; u8 *udp = iph + ihl;
            if (iph[9] == 17 && rd16(udp + 2) == to_port) {
                int ul = rd16(udp + 4);
                static u8 copy[1600];
                if (ul < 8) { nic_recv_done(); continue; }
                if (ul - 8 > (int)sizeof copy) ul = (int)sizeof copy + 8;
                memcpy(copy, udp + 8, ul - 8);
                *len = (u32)(ul - 8);
                nic_recv_done();
                return copy;
            }
        }
        nic_recv_done();
    }
    return 0;
}

static u32 dhcp_xid;
static void dhcp_send(u8 kind, u32 reqip, u32 server)
{
    int o = eth_start(bcast, 0x0800);
    u8 *ip = frame + o, *u = ip + 20, *d = u + 8; int dl;
    memset(d, 0, 300);
    d[0] = 1; d[1] = 1; d[2] = 6;
    memcpy(d + 4, &dhcp_xid, 4); wrbe16(d + 10, 0x8000);
    memcpy(d + 28, mac, 6);
    d[236] = 0x63; d[237] = 0x82; d[238] = 0x53; d[239] = 0x63;
    {
        u8 *op = d + 240;
        *op++ = 53; *op++ = 1; *op++ = kind;
        *op++ = 55; *op++ = 4; *op++ = 1; *op++ = 3; *op++ = 6; *op++ = 51;
        if (reqip) { *op++ = 50; *op++ = 4; memcpy(op, &reqip, 4); op += 4; }
        if (server) { *op++ = 54; *op++ = 4; memcpy(op, &server, 4); op += 4; }
        *op++ = 255; dl = (int)(op - d);
    }
    wrbe16(u + 0, 68); wrbe16(u + 2, 67); wrbe16(u + 4, (u16)(8 + dl)); u[6] = 0; u[7] = 0;
    memset(ip, 0, 20);
    ip[0] = 0x45; wrbe16(ip + 2, (u16)(20 + 8 + dl));
    ip[4] = (u8)(ip_id >> 8); ip[5] = (u8)ip_id; ip_id++;
    ip[8] = 64; ip[9] = 17;
    memset(ip + 12, 0, 4); memset(ip + 16, 0xFF, 4);
    { u16 c = cksum(ip, 20, 0); ip[10] = (u8)(c >> 8); ip[11] = (u8)c; }
    nic_send(frame, o + 20 + 8 + dl);
}
static const u8 *dhcp_opt(const u8 *d, int n, u8 want, int *len)
{
    int i = 240;
    while (i < n && d[i] != 255) {
        if (d[i] == 0) { i++; continue; }
        if (d[i] == want) { *len = d[i + 1]; return d + i + 2; }
        i += 2 + d[i + 1];
    }
    return 0;
}
static int dhcp_reap(u32 ms, u32 *yip, u32 *srv, u32 *mask, u32 *gw, u32 *dns)
{
    u32 n; u8 *d = udp_wait(68, ms, &n);
    int l; const u8 *o;
    if (!d || n < 240 || memcmp(&dhcp_xid, d + 4, 4)) return 0;
    int type = 0;
    o = dhcp_opt(d, n, 53, &l); if (o) type = o[0];
    memcpy(yip, d + 16, 4);
    o = dhcp_opt(d, n, 54, &l); if (o && l == 4) memcpy(srv, o, 4);
    o = dhcp_opt(d, n, 1, &l);  if (o && l == 4) memcpy(mask, o, 4);
    o = dhcp_opt(d, n, 3, &l);  if (o && l >= 4) memcpy(gw, o, 4);
    o = dhcp_opt(d, n, 6, &l);  if (o && l >= 4) memcpy(dns, o, 4);
    return type;
}
static int do_dhcp(void)
{
    u32 yip = 0, srv = 0, mask = 0, gw = 0, dns = 0; int try_;
    dhcp_xid = K->seed() ^ (K->ms() << 8) ^ 0xB0510Full;
    my_ip = 0; gw_known = 0;
    for (try_ = 0; try_ < 4; try_++) { dhcp_send(1, 0, 0); if (dhcp_reap(1200, &yip, &srv, &mask, &gw, &dns) == 2 && yip) break; yip = 0; }
    if (!yip) { pr("BN: nadie contesto el DHCP (no hay servidor en la red)\n"); return 1; }
    for (try_ = 0; try_ < 4; try_++) {
        dhcp_send(3, yip, srv);
        if (dhcp_reap(1200, &yip, &srv, &mask, &gw, &dns) == 5) {
            my_ip = yip; my_mask = mask ? mask : 0x00FFFFFF; my_gw = gw; my_dns = dns;
            if (K->ver >= 20 && K->net_state) K->net_state(1, yip);      /* el icono de red del escritorio */
            return 0;
        }
    }
    pr("BN: el servidor no confirmo la IP (sin ACK)\n"); return 1;
}
static void show_cfg(void)
{
    pr("  IP:      "); prip(my_ip); pr("\n");
    pr("  mascara: "); prip(my_mask); pr("\n");
    pr("  gateway: "); prip(my_gw); pr("\n");
    pr("  DNS:     "); prip(my_dns); pr("\n");
}

/* ================================================================= DNS ============ */
/* escribe "www.ejemplo.com" como etiquetas 3www7ejemplo3com0; devuelve bytes escritos */
static int dns_name(u8 *o, const char *name)
{
    int w = 0, start = 0, i = 0;
    for (;;) {
        char c = name[i];
        if (c == '.' || c == 0) {
            int lenpos = w; o[w++] = 0;
            int j; for (j = start; j < i; j++) o[w++] = (u8)name[j];
            o[lenpos] = (u8)(i - start);
            if (!c) break;
            start = i + 1;
        }
        i++;
    }
    o[w++] = 0;
    return w;
}
/* salta un nombre DNS (con compresion) empezando en off; devuelve el offset siguiente */
static int dns_skip(const u8 *m, int n, int off)
{
    while (off < n) {
        u8 l = m[off];
        if (l == 0) return off + 1;
        if ((l & 0xC0) == 0xC0) return off + 2;
        off += 1 + l;
    }
    return n;
}
static u32 dns_resolve(const char *name)
{
    static u8 q[600];
    u16 id = (u16)(K->seed() ^ K->ms());
    int ql, try_;
    wrbe16(q + 0, id); wrbe16(q + 2, 0x0100);      /* RD */
    wrbe16(q + 4, 1); wrbe16(q + 6, 0); wrbe16(q + 8, 0); wrbe16(q + 10, 0);
    ql = 12 + dns_name(q + 12, name);
    wrbe16(q + ql, 1); wrbe16(q + ql + 2, 1); ql += 4;    /* A, IN */

    for (try_ = 0; try_ < 3; try_++) {
        u32 n; u8 *r;
        if (udp_send(my_dns, 40000 + (id & 0x3FF), 53, q, ql)) return 0;
        r = udp_wait(40000 + (id & 0x3FF), 1500, &n);
        if (!r || n < 12 || rd16(r) != id) continue;
        int qd = rd16(r + 4), an = rd16(r + 6), off = 12, k;
        for (k = 0; k < qd; k++) { off = dns_skip(r, n, off); off += 4; }
        for (k = 0; k < an && off + 10 <= (int)n; k++) {
            int type, rdl;
            off = dns_skip(r, n, off);
            if (off + 10 > (int)n) break;
            type = rd16(r + off); rdl = rd16(r + off + 8);
            off += 10;
            if (type == 1 && rdl == 4) { u32 ip; memcpy(&ip, r + off, 4); return ip; }   /* A */
            off += rdl;                                /* CNAME u otro: seguimos */
        }
        return 0;
    }
    return 0;
}

/* ================================================================= TCP ============ */
static u32 t_peer, t_lport, t_rport, t_snd, t_rcv;
static int t_state;                     /* 0 cerrado, 1 establecido, 2 el otro cerro (FIN) */
static u8 sb[2048]; static int sb_len, sb_pos;   /* buffer de sobra de la lectura en flujo */

static u16 tcp_cksum(const u8 *seg, int n, u32 src, u32 dst)
{
    u32 s = 0; const u8 *a = (const u8 *)&src, *b = (const u8 *)&dst;
    s += (a[0] << 8 | a[1]) + (a[2] << 8 | a[3]);
    s += (b[0] << 8 | b[1]) + (b[2] << 8 | b[3]);
    s += 6; s += n;
    int i; for (i = 0; i + 1 < n; i += 2) s += (u32)seg[i] << 8 | seg[i + 1];
    if (i < n) s += (u32)seg[i] << 8;
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (u16)~s;
}
/* manda un segmento TCP con banderas flags y data[dn] */
static int tcp_out(u8 flags, const u8 *data, int dn, int mss_opt)
{
    static u8 seg[1600];
    int hl = mss_opt ? 24 : 20;
    memset(seg, 0, hl);
    wrbe16(seg + 0, (u16)t_lport); wrbe16(seg + 2, (u16)t_rport);
    wrbe32(seg + 4, t_snd); wrbe32(seg + 8, t_rcv);
    seg[12] = (u8)((hl / 4) << 4); seg[13] = flags;
    wrbe16(seg + 14, 64240);
    if (mss_opt) { seg[20] = 2; seg[21] = 4; wrbe16(seg + 22, 1460); }
    if (dn) memcpy(seg + hl, data, dn);
    { u16 c = tcp_cksum(seg, hl + dn, my_ip, t_peer); seg[16] = (u8)(c >> 8); seg[17] = (u8)c; }
    return send_ip(t_peer, 6, seg, hl + dn);
}
/* espera un segmento TCP de nuestra conexion; devuelve puntero al segmento (dentro de rx) y *seglen (TCP+datos),
 * o 0 si vence. El llamante NO hace nic_recv_done (ya se hizo copiando). */
static u8 tcpseg[1600];
static int tcp_in(u32 ms, int *seglen)
{
    u32 t0 = K->ms();
    while (K->ms() - t0 < ms) {
        u32 n; u8 *p = nic_recv(&n);
        if (!p) { if (esperar() == 27) return 0; continue; }
        if (n >= 14 && rd16(p + 12) == 0x0806) { arp_see(p, n); nic_recv_done(); continue; }
        if (n >= 34 && rd16(p + 12) == 0x0800) {
            u8 *iph = p + 14; int ihl = (iph[0] & 0xF) * 4, tl = rd16(iph + 2) - ihl;
            u32 src; memcpy(&src, iph + 12, 4);
            if (iph[9] == 6 && src == t_peer) {
                u8 *tcp = iph + ihl;
                if (rd16(tcp) == t_rport && rd16(tcp + 2) == t_lport && tl > 0 && tl <= (int)sizeof tcpseg) {
                    memcpy(tcpseg, tcp, tl); *seglen = tl; nic_recv_done(); return 1;
                }
            }
        }
        nic_recv_done();
    }
    return 0;
}
static int tcp_connect(u32 ip, u16 port)
{
    int try_, sl;
    t_peer = ip; t_rport = port; t_lport = 20000 + (K->seed() & 0x3FFF);
    t_snd = K->seed() ^ (K->ms() << 3); t_rcv = 0; t_state = 0;
    sb_len = sb_pos = 0;
    for (try_ = 0; try_ < 5; try_++) {
        if (tcp_out(0x02, 0, 0, 1)) return 1;       /* SYN */
        while (tcp_in(800, &sl)) {
            u8 fl = tcpseg[13];
            if ((fl & 0x04)) return 1;              /* RST: nadie escucha */
            if ((fl & 0x12) == 0x12) {              /* SYN|ACK */
                t_rcv = rd32(tcpseg + 4) + 1;
                t_snd += 1;
                if (rd32(tcpseg + 8) != t_snd) continue;
                tcp_out(0x10, 0, 0, 0);             /* ACK */
                t_state = 1;
                return 0;
            }
        }
    }
    return 1;
}

/* ---- barra de progreso: "Bajando [#######.........] 45%  120/266 KB" ----
 * El ancho sale de las columnas de la consola de ese momento (cambia con LETRA y con la resolucion). Solo se dibuja
 * en transferencias de >= 32 KB (la lista del hub son unos pocos KB) y nunca en modo raw (la pantalla es del programa). */
#define BAR_MIN 32768u
static u32 bar_last, bar_shown;
/* En modo raw la pantalla es del programa que pidio la URL, asi que la barra no se imprime: se le pasa el avance
 * por este callback (ver bnraw_prog en bnraw.h) y el la dibuja donde quiera. Si devuelve != 0, se corta. */
static int (*raw_prog)(void *, int, unsigned, unsigned, int);
static void *raw_proguser;
static int raw_stop;                                 /* el programa canceló: dejar de recibir */
static void bar(const char *label, u32 done, u32 total, int final)
{
    int cols = 80, rows = 25, w, fill, i, pct, k = 0;
    char line[200];
    u32 now;
    if (raw_prog) {                                  /* aqui no vale BAR_MIN: hasta una pagina chica cuenta */
        now = K->ms();
        if (!final && bar_shown && now - bar_last < 150) return;
        bar_last = now; bar_shown = 1;
        /* las dos unicas etiquetas son "Bajando" y "Subiendo" */
        if (raw_prog(raw_proguser, label[0] == 'S' ? BNRAW_SUBE : BNRAW_BAJA, done, total, final))
            raw_stop = 1;
        return;
    }
    if (quiet) return;
    if (total && total < BAR_MIN) return;
    now = K->ms();
    if (!final && !(total && done >= total) && bar_shown && now - bar_last < 150) return;     /* ~6 repintados por segundo bastan */
    bar_last = now; bar_shown = 1;
    if (K->ver >= 12 && K->con_size) K->con_size(&cols, &rows);
    if (cols < 20) cols = 20;
    if (cols > 190) cols = 190;
    { const char *l = label; line[k++] = '\r'; while (*l && k < 14) line[k++] = *l++; line[k++] = ' '; }
    if (total) {
        int fixed = k + 2 + 5 + 14;                              /* [ ]  100%  nnnn/nnnn KB */
        w = cols - fixed - 1;
        if (w < 8) w = 8;
        pct = (int)((unsigned long long)done * 100 / total);
        if (pct > 100) pct = 100;
        fill = (int)((unsigned long long)done * (unsigned)w / total);
        if (fill > w) fill = w;
        line[k++] = '[';
        for (i = 0; i < w; i++) line[k++] = i < fill ? '#' : (char)0xFA;   /* 0xFA = punto medio en CP437 */
        line[k++] = ']';
        line[k++] = ' ';
        if (pct >= 100) line[k++] = '1', line[k++] = '0', line[k++] = '0';
        else { if (pct >= 10) line[k++] = (char)('0' + pct / 10); else line[k++] = ' '; line[k++] = (char)('0' + pct % 10); }
        line[k++] = '%'; line[k++] = ' ';
    }
    { char t[24]; int n = 0, j; u32 kb = done >> 10, tk = total >> 10;
      char r[12]; int m = 0; if (!kb) r[m++] = '0'; while (kb) { r[m++] = (char)('0' + kb % 10); kb /= 10; } while (m) t[n++] = r[--m];
      if (total) { t[n++] = '/'; if (!tk) r[m++] = '0'; while (tk) { r[m++] = (char)('0' + tk % 10); tk /= 10; } while (m) t[n++] = r[--m]; }
      t[n++] = ' '; t[n++] = 'K'; t[n++] = 'B';
      for (j = 0; j < n && k < 198; j++) line[k++] = t[j]; }
    line[k] = 0;
    K->print(line);
    if (final) K->print("\n");
}
static void bar_end(void) { if (bar_shown) { K->print("\n"); bar_shown = 0; } }
/* Content-Length de lo ya recibido en httpbuf (0 si aun no llego la cabecera o no la hay) y donde empieza el cuerpo */
static u32 hdr_total(int got)
{
    int i, hs = -1;
    for (i = 0; i + 3 < got && i < 4096; i++)
        if (httpbuf[i] == '\r' && httpbuf[i+1] == '\n' && httpbuf[i+2] == '\r' && httpbuf[i+3] == '\n') { hs = i + 4; break; }
    if (hs < 0) return 0;
    for (i = 0; i + 16 < hs; i++) {
        static const char *k = "content-length:"; int j = 0;
        while (k[j] && ((httpbuf[i + j] | 0x20) == k[j])) j++;
        if (!k[j]) { u32 v = 0; i += j; while (i < hs && httpbuf[i] == ' ') i++;
                     while (i < hs && httpbuf[i] >= '0' && httpbuf[i] <= '9') v = v * 10 + (u32)(httpbuf[i++] - '0');
                     return v + (u32)hs; }
    }
    return 0;
}
static int tcp_send(const u8 *data, int n)
{
    int sl;
    if (tcp_out(0x18, data, n, 0)) return 1;        /* PSH|ACK */
    t_snd += n;
    /* esperamos el ACK (si no llega, el servidor igual nos mandara la respuesta) */
    { u32 t0 = K->ms(); while (K->ms() - t0 < 500) { if (!tcp_in(200, &sl)) break; if (rd32(tcpseg + 8) >= t_snd && (tcpseg[13] & 0x01) == 0) break; if (tcpseg[13] & 0x01) { t_rcv = rd32(tcpseg + 4) + 1; } } }
    return 0;
}
/* recibe hasta max bytes en out; devuelve cuantos (hasta que el otro cierra o vence) */
static int tcp_recv(u8 *out, int max)
{
    int got = 0, sl, idle = 0;
    while (idle < 50) {                             /* ~ varios segundos sin datos => fin */
        if (!tcp_in(400, &sl)) { idle++; continue; }
        idle = 0;
        int thl = (tcpseg[12] >> 4) * 4, dn = sl - thl;
        u8 fl = tcpseg[13];
        u32 seq = rd32(tcpseg + 4);
        int enorden = (seq == t_rcv);               /* un FIN fuera de orden NO cierra: faltan datos antes */
        if (dn > 0 && enorden) {
            if (got + dn > max) dn = max - got;
            memcpy(out + got, tcpseg + thl, dn);
            got += dn; t_rcv += (sl - thl);
            tcp_out(0x10, 0, 0, 0);                 /* ACK */
            if (out == httpbuf) { u32 tt = hdr_total(got); bar("Bajando", (u32)got, tt, 0); if (tt && (u32)got >= tt && !(fl & 0x01)) break; }
            if (raw_stop) break;
        } else if (dn > 0) {
            tcp_out(0x10, 0, 0, 0);                 /* fuera de orden: re-ACK */
            continue;
        }
        if ((fl & 0x01) && (dn > 0 || seq == t_rcv)) {   /* FIN (en orden) */
            t_rcv += 1; tcp_out(0x10, 0, 0, 0); t_state = 2; break;
        }
        if (fl & 0x04) { t_state = 0; break; }      /* RST */
        if (got >= max) break;
    }
    return got;
}
static void tcp_close(void)
{
    int sl;
    if (t_state == 1) { tcp_out(0x11, 0, 0, 0); t_snd += 1; tcp_in(400, &sl); }  /* FIN|ACK */
    t_state = 0;
}

/* ---- lectura/escritura en flujo (lo usa el TLS) ---- */
static int tcp_stream_read(u8 *out, int max)
{
    int sl;
    if (sb_pos < sb_len) { int t = sb_len - sb_pos; if (t > max) t = max; memcpy(out, sb + sb_pos, t); sb_pos += t; return t; }
    if (t_state == 2) return 0;
    for (;;) {
        if (!tcp_in(20000, &sl)) return -1;
        int thl = (tcpseg[12] >> 4) * 4, dn = sl - thl; u8 fl = tcpseg[13]; u32 seq = rd32(tcpseg + 4);
        if (fl & 0x04) { t_state = 0; return 0; }               /* RST */
        if (dn > 0 && seq == t_rcv) {
            t_rcv += dn;
            if (fl & 0x01) { t_rcv += 1; t_state = 2; }
            tcp_out(0x10, 0, 0, 0);
            if (dn > max) { memcpy(out, tcpseg + thl, max); sb_len = dn - max; memcpy(sb, tcpseg + thl + max, sb_len); sb_pos = 0; return max; }
            memcpy(out, tcpseg + thl, dn); return dn;
        }
        if (dn > 0) { tcp_out(0x10, 0, 0, 0); continue; }        /* fuera de orden: re-ACK (y su FIN no cuenta) */
        if ((fl & 0x01) && seq == t_rcv) { t_rcv += 1; tcp_out(0x10, 0, 0, 0); t_state = 2; return 0; }
    }
}
static int tcp_stream_write(const u8 *data, int n)
{
    int off = 0;
    while (off < n) { int c = n - off; if (c > 1400) c = 1400; if (tcp_out(0x18, data + off, c, 0)) return -1; t_snd += c; off += c; }
    return 0;
}
static int io_send(void *x, const u8 *p, int n) { (void)x; return tcp_stream_write(p, n) ? -1 : n; }
static int io_recv(void *x, u8 *p, int n) { (void)x; return tcp_stream_read(p, n); }
static tls_conn tlsc;
/* ---- certificados que acepto el usuario: /ETC/TLS.CFG, "host huella" por renglon (0008) ---- */
#define EXC_MAX 8192
static char exc_buf[EXC_MAX];
static const char *const exc_donde[] = { "HD0.1:/ETC/TLS.CFG", "HD1.1:/ETC/TLS.CFG", "HD2.1:/ETC/TLS.CFG", "HD3.1:/ETC/TLS.CFG", "USB0.1:/ETC/TLS.CFG", 0 };
static const char *exc_ruta = "HD0.1:/ETC/TLS.CFG";
static const char *excepciones(void)
{
    static int leido; unsigned total; int i, n;
    if (!leido) {
        leido = 1;
        for (i = 0; exc_donde[i]; i++) {
            total = 0;
            n = K->read(exc_donde[i], exc_buf, EXC_MAX - 1, &total);
            if (n > 0) { exc_buf[n] = 0; exc_ruta = exc_donde[i]; break; }
            exc_buf[0] = 0;
        }
    }
    return exc_buf;
}
static int cert_malo;                                /* 0008: el certificado no valia: reintentar no lo arregla */

/* raíces de confianza: certs DER concatenados en /ROOTS.DER (lo arma 'make roots', y las imagenes ya lo
 * meten solas). rootn = cuantas raices enteras hay: si el archivo no cupo en rootbuf, la ultima queda a
 * medias y no se cuenta, asi no se descarta una cadena buena por un cert cortado. */
static u8 rootbuf[262144]; static int rootlen, rootn, roottrunc;
static const u8 *rootp = rootbuf;                    /* rootbuf, o la copia de la cache */
static void load_roots(void)
{
    static const char *const where[] = { "HD0.1:/ROOTS.DER", "HD1.1:/ROOTS.DER", "HD2.1:/ROOTS.DER", "HD3.1:/ROOTS.DER", "USB0.1:/ROOTS.DER", "HD0:/ROOTS.DER", 0 };
    unsigned total; int i, n;
    rootlen = 0; rootn = 0; roottrunc = 0; rootp = rootbuf;
    if (bc && bc->rootlen) {                         /* ya leido en una peticion anterior */
        rootp = (const u8 *)(unsigned long)(net_bank + BNC_ROOTS);
        rootlen = (int)bc->rootlen; rootn = (int)bc->rootn; roottrunc = (int)bc->roottrunc;
        return;
    }
    for (i = 0; where[i]; i++) {
        total = 0;
        n = K->read(where[i], (char *)rootbuf, (int)sizeof rootbuf, &total);
        if (n > 100) { rootlen = n; roottrunc = (total > (unsigned)n); break; }
    }
    if (!rootlen) return;
    {   /* recorre los SEQUENCE de nivel 0 y se queda solo con los que estan completos */
        const u8 *p = rootbuf; int left = rootlen;
        while (left > 4 && p[0] == 0x30) {
            int l, used;
            if (p[1] & 0x80) { int nb = p[1] & 0x7F, k; if (nb < 1 || nb > 3) break; l = 0; for (k = 0; k < nb; k++) l = l << 8 | p[2 + k]; used = 2 + nb + l; }
            else { l = p[1]; used = 2 + l; }
            if (used > left) { roottrunc = 1; break; }
            rootn++; p += used; left -= used;
        }
        rootlen = (int)(p - rootbuf);        /* no le pases a TLS una cola cortada */
    }
    if (bc && rootlen) {
        memcpy((void *)(unsigned long)(net_bank + BNC_ROOTS), rootbuf, (unsigned long)rootlen);
        bc->rootlen = (u32)rootlen; bc->rootn = (u32)rootn; bc->roottrunc = (u32)roottrunc;
    }
}

/* ================================================================= HTTP ============ */
/* separa "http://host[:port]/ruta" ; devuelve 0 si ok */
static int url_parse(const char *url, char *host, int hmax, u16 *port, const char **path, int *tls)
{
    int i = 0;
    *tls = 0; *port = 80;
    if (istarts(url, "https://")) { url += 8; *tls = 1; *port = 443; }
    else if (istarts(url, "http://")) url += 7;
    while (url[i] && url[i] != '/' && url[i] != ':' && i < hmax - 1) { host[i] = url[i]; i++; }
    host[i] = 0;
    if (url[i] == ':') { u16 p = 0; i++; while (url[i] >= '0' && url[i] <= '9') { p = (u16)(p * 10 + (url[i] - '0')); i++; } *port = p ? p : *port; }
    *path = url[i] ? url + i : "/";
    return host[0] ? 0 : 1;
}
static u32 parse_ip(const char *s)
{
    u32 ip = 0; int part = 0, val = 0, dig = 0;
    for (;; s++) {
        if (*s >= '0' && *s <= '9') { val = val * 10 + (*s - '0'); dig = 1; if (val > 255) return 0; }
        else if (*s == '.' || *s == 0 || *s == '/' || *s == ':') {
            if (!dig || part > 3) return 0;
            ip |= (u32)val << (part * 8); part++; val = 0; dig = 0;
            if (*s != '.') break;
        } else return 0;
    }
    return part == 4 ? ip : 0;
}
/* host -> IP: si es a.b.c.d se usa tal cual, si no se resuelve por DNS */
static u32 host_ip(const char *host)
{
    u32 ip = parse_ip(host);
    if (ip) return ip;
    if (bc) {
        int i, k;
        for (i = 0; i < BNC_NDNS; i++) {
            if (!bc->dns[i].ip || K->ms() - bc->dns[i].t > BNC_DNSTTL) continue;
            for (k = 0; host[k] && host[k] == bc->dns[i].host[k]; k++) { }
            if (!host[k] && !bc->dns[i].host[k]) return bc->dns[i].ip;
        }
    }
    pr("DNS "); pr(host); pr(" -> ");
    ip = dns_resolve(host);
    if (ip && bc) {
        int i = (int)(bc->dnext++ % BNC_NDNS), k;
        for (k = 0; host[k] && k < 59; k++) bc->dns[i].host[k] = host[k];
        if (host[k]) bc->dns[i].ip = 0;              /* nombre demasiado largo: no se guarda */
        else { bc->dns[i].host[k] = 0; bc->dns[i].ip = ip; bc->dns[i].t = K->ms(); }
    }
    if (ip) { prip(ip); pr("\n"); } else pr("(no resolvio)\n");
    return ip;
}
/* ¿la cabecera [0,hs) tiene "transfer-encoding: chunked"? */
static int is_chunked(int hs)
{
    int i; const char *k = "transfer-encoding:";
    for (i = 0; i < hs; i++) {
        int j = 0; while (k[j] && i + j < hs && lower((char)httpbuf[i + j]) == k[j]) j++;
        if (!k[j]) { int p = i + j; while (p < hs && httpbuf[p] == ' ') p++; return (p + 7 <= hs && lower((char)httpbuf[p]) == 'c'); }
    }
    return 0;
}
/* decodifica el cuerpo chunked en su sitio; devuelve la nueva longitud del cuerpo */
static int dechunk(int hs, int total)
{
    int rp = hs, wp = hs;
    while (rp < total) {
        int sz = 0; char c;
        while (rp < total && (c = (char)httpbuf[rp]) != '\r') { int d; if (c >= '0' && c <= '9') d = c - '0'; else if (c >= 'a' && c <= 'f') d = c - 'a' + 10; else if (c >= 'A' && c <= 'F') d = c - 'A' + 10; else break; sz = sz * 16 + d; rp++; }
        while (rp < total && httpbuf[rp] != '\n') rp++;
        rp++;                                       /* salta \n */
        if (sz <= 0) break;
        if (rp + sz > total) sz = total - rp;
        { int k; for (k = 0; k < sz; k++) httpbuf[wp + k] = httpbuf[rp + k]; }
        wp += sz; rp += sz;
        if (rp + 2 <= total && httpbuf[rp] == '\r') rp += 2;   /* \r\n tras el chunk */
    }
    return wp;
}

/* baja una URL a httpbuf. Devuelve 0 si llegó respuesta; *status = código HTTP, [*bs,*total) = cuerpo (ya de-chunked). */
/* Una peticion HTTP completa. method = "GET" o "POST"; si body != 0 se manda como cuerpo.
 * Deja la respuesta en httpbuf: *bs = donde empieza el cuerpo, *total = bytes en total. */
static const char *req_ctype;            /* tipo del cuerpo del POST (0 = octet-stream) */
/* Copias acotadas para armar la peticion: nunca escriben mas alla de REQMAX-1 y siempre dejan el 0 al final.
 * Si el texto no cabe, devuelven REQMAX-1 y el llamante lo nota (ver http_req1). */
#define REQMAX 2048
static int putn(char *d, int rl, const char *s, int max)
{
    while (*s && max-- > 0 && rl < REQMAX - 1) d[rl++] = *s++;
    d[rl] = 0;
    return rl;
}
static int put(char *d, int rl, const char *s) { return putn(d, rl, s, REQMAX); }

static int http_req1(const char *method, const char *url, const u8 *body, int blen,
                     int *status, int *bs, int *total)
{
    char host[128]; const char *path; u16 port; u32 ip; int use_tls;
    static char req[REQMAX];
    int rl = 0, i, bodyn, hs = -1;
    *status = 0; *bs = 0; *total = 0;
    if (url_parse(url, host, sizeof host, &port, &path, &use_tls)) return 1;
    ip = host_ip(host);
    if (!ip) return 1;
    pr("Conectando a "); prip(ip); pr(":"); prd(port); pr(use_tls ? " (TLS) ...\n" : " ...\n");
    if (tcp_connect(ip, port)) { pr("BN: no pude conectar (TCP)\n"); return 1; }

    if (use_tls) {
        int hr;
        tlsc.log = pr;
        load_roots();
        if (rootlen) tls_trust(&tlsc, rootp, rootlen);
        tlsc.excep = excepciones();
        tlsc.ahora = K->ver >= 25 && K->net_state ? (u32)K->net_state(11, 0) : 0;      /* hora UTC, para las fechas */
        tls_seed(K->seed() ^ (K->ms() << 11) ^ ((u32)mac[5] << 3) ^ (u32)mac[4]);
        {   unsigned t_hs = K->ms();
            hr = tls_connect(&tlsc, 0, io_send, io_recv, host);
            t_hs = K->ms() - t_hs;
            if (!hr) { pr("TLS: handshake en "); prd(t_hs); pr(" ms\n"); } }
        if (hr == -2) { pr("BN: el certificado del servidor NO es de fiar; cancelo.\n"); tcp_close(); cert_malo = 1;
            pr("    Si es un servidor TUYO: BN \"confiar "); pr(host); if (port != 443) { pr(":"); prd(port); } pr("\"\n"); return 1; }
        if (hr) { pr("BN: fallo el handshake TLS\n"); tcp_close(); return 1; }
        if (tlsc.verified == 2) pr("TLS 1.3: certificado aceptado por ti (cifrado).\n");
        else if (tlsc.verified) { pr("TLS 1.3: certificado VERIFICADO contra "); prd((u32)rootn); pr(" raices (AES-128-GCM, X25519, ECDSA P-256/P-384).\n"); }
        else if (!rootlen) pr("TLS 1.3 listo (cifrado) pero NO verificado: no hay ROOTS.DER en el disco (copialo a la raiz) o usa NET. La conexion va cifrada igual.\n");
        else { pr("TLS 1.3 listo (cifrado) pero con la identidad SIN confirmar (el motivo, arriba). Raices: "); prd((u32)rootn); pr("\n");
               if (roottrunc) pr("BN: ROOTS.DER no cupo entero en memoria; puede faltar justo la raiz de este servidor.\n"); }
    }

    /* La peticion se armaba copiando method, path, host y las cabeceras en req[] sin mirar cuanto cabia. Una URL
     * larga (las de upload.wikimedia.org pasan de 300 caracteres, y NetSurf ni las recorta: URLMAX de COSMOS es
     * 1024) se salia de req y pisaba lo que hubiera detras en el .bss de BN: los anillos de la tarjeta, el
     * contexto TLS... y el sistema se reiniciaba. Puede ser lo que le paso a Nomura con el OGG de Wikimedia.
     * Ahora todo pasa por put(), que corta, y si no cabe la peticion se dice y no se manda. */
    rl = 0;
    rl = put(req, rl, method);
    rl = put(req, rl, " ");
    rl = put(req, rl, path);
    rl = put(req, rl, " HTTP/1.1\r\nHost: ");
    rl = put(req, rl, host);
    rl = put(req, rl, "\r\nUser-Agent: BN/1 (BASIC-OS)\r\nAccept: */*\r\nConnection: close\r\n");
    if (body) {                                      /* POST: hay que anunciar el tamano del cuerpo */
        char d[12], n[12]; int k = 0, j = 0, v = blen;
        rl = put(req, rl, "Content-Type: ");
        rl = putn(req, rl, req_ctype ? req_ctype : "application/octet-stream", 100);
        rl = put(req, rl, "\r\nContent-Length: ");
        if (!v) d[k++] = '0';
        while (v) { d[k++] = (char)('0' + v % 10); v /= 10; }
        while (k) n[j++] = d[--k];                   /* al reves: se genero del digito menos significativo */
        n[j] = 0;
        rl = put(req, rl, n);
        rl = put(req, rl, "\r\n");
    }
    rl = put(req, rl, "\r\n");
    if (rl >= REQMAX - 1) {                          /* se corto: mandarla a medias seria peor que no mandarla */
        pr("BN: la direccion es demasiado larga para una peticion HTTP (mas de ");
        prd(REQMAX - 1); pr(" bytes con las cabeceras).\n");
        tcp_close();
        return 1;
    }

    if (use_tls) {
        if (tls_write(&tlsc, (u8 *)req, rl)) { pr("BN: fallo al enviar (TLS)\n"); tcp_close(); return 1; }
        /* el cuerpo va en trozos: un record TLS no puede con megabytes de golpe */
        { int off = 0;
          while (body && off < blen) {
              int c = blen - off; if (c > 8192) c = 8192;
              if (tls_write(&tlsc, body + off, c)) { pr("BN: fallo al enviar el cuerpo (TLS)\n"); tcp_close(); return 1; }
              off += c;
              bar("Subiendo", (u32)off, (u32)blen, 0);
          } }
        bar_end();
        bodyn = 0;
        for (;;) { int r = tls_read(&tlsc, httpbuf + bodyn, HTTPMAX - 1 - bodyn); if (r <= 0) break; bodyn += r; { u32 tt = hdr_total(bodyn); bar("Bajando", (u32)bodyn, tt, 0); if (tt && (u32)bodyn >= tt) break; } if (raw_stop || bodyn >= (int)HTTPMAX - 1) break; }
    } else {
        if (tcp_send((u8 *)req, rl)) { pr("BN: fallo al enviar\n"); tcp_close(); return 1; }
        { int off = 0;
          while (body && off < blen) {
              int c = blen - off; if (c > 8192) c = 8192;
              if (tcp_send((u8 *)body + off, c)) { pr("BN: fallo al enviar el cuerpo\n"); tcp_close(); return 1; }
              off += c;
              bar("Subiendo", (u32)off, (u32)blen, 0);
          } }
        bar_end();
        bodyn = tcp_recv(httpbuf, HTTPMAX - 1);
    }
    if (bar_shown) { u32 t = hdr_total(bodyn); bar("Bajando", (u32)bodyn, t ? t : (u32)bodyn, 1); bar_shown = 0; }
    tcp_close();
    if (bodyn <= 0) { pr("BN: sin respuesta\n"); return 1; }
    {   /* con Content-Length sabemos cuanto tenia que llegar: si falta, la conexion se corto -> se reintenta */
        u32 tt = hdr_total(bodyn);
        if (tt && (u32)bodyn < tt && !raw_stop && bodyn < (int)HTTPMAX - 1) {
            pr("BN: la descarga se corto ("); prd((u32)bodyn); pr(" de "); prd(tt); pr(" bytes).\n");
            return 1;
        }
    }
    httpbuf[bodyn] = 0;

    for (i = 0; i + 3 < bodyn; i++)
        if (httpbuf[i] == '\r' && httpbuf[i+1] == '\n' && httpbuf[i+2] == '\r' && httpbuf[i+3] == '\n') { hs = i + 4; break; }
    if (hs < 0) hs = 0;
    /* código de estado: "HTTP/1.x NNN" */
    { int p = 0; while (p < bodyn && httpbuf[p] != ' ') p++; p++; while (p < bodyn && httpbuf[p] >= '0' && httpbuf[p] <= '9') { *status = *status * 10 + (httpbuf[p] - '0'); p++; } }
    if (is_chunked(hs)) bodyn = dechunk(hs, bodyn);
    *bs = hs; *total = bodyn;
    return 0;
}

/* ¿Vale la pena volver a intentar con este codigo? Render apaga los servicios gratis cuando nadie los
 * usa, y mientras despierta contesta 502/503 — y a veces 404, con el servidor ya levantado pero las
 * rutas todavia sin cargar. Esos si se reintentan. Un 400/401/403 no va a cambiar por insistir. */
static int vale_reintentar(int status, int es_post)
{
    if (!status) return 1;                            /* no conecto, o se corto sin respuesta */
    if (status == 404) return !es_post;               /* en un POST, un 404 es la ruta mal escrita */
    if (status == 408 || status == 425 || status == 429) return 1;
    if (status >= 500 && status < 600) return 1;
    return 0;
}

#define REINTENTOS 4                                  /* intentos en total, no extras */

/* Igual que http_req1, pero insiste: hasta REINTENTOS pasadas, esperando mas cada vez. */
static int http_req(const char *method, const char *url, const u8 *body, int blen,
                    int *status, int *bs, int *total)
{
    static const int espera[REINTENTOS] = { 0, 700, 1800, 4000 };   /* ms antes de cada intento */
    int intento, rc = 1, es_post = (method[0] == 'P');
    cert_malo = 0;
    for (intento = 0; intento < REINTENTOS; intento++) {
        if (intento) {
            int t;
            pr("BN: intento "); prd((u32)(intento + 1)); pr(" de "); prd((u32)REINTENTOS);
            pr(", espero "); prd((u32)espera[intento]); pr(" ms (ESC corta) ...\n");
            for (t = 0; t < espera[intento]; t += 50) {
                if (esperar() == 27) { pr("BN: cancelado.\n"); return 1; }   /* ESC, como en los demas lazos */
                K->sleep(50);
            }
        }
        rc = http_req1(method, url, body, blen, status, bs, total);
        if (cert_malo) return rc;
        if (raw_stop) return rc;                      /* lo cancelo el programa: no insistir */
        if (!vale_reintentar(rc ? 0 : *status, es_post)) return rc;
        if (!rc) { pr("BN: el servidor contesto "); prd((u32)*status); pr(".\n"); }
    }
    pr("BN: me rendi tras "); prd((u32)REINTENTOS); pr(" intentos.\n");
    return rc;
}

static int http_fetch(const char *url, int *status, int *bs, int *total)
{
    return http_req("GET", url, 0, 0, status, bs, total);
}

static int do_get(const char *url)
{
    int status, hs, bodyn, i;
    if (http_fetch(url, &status, &hs, &bodyn)) return 1;
    {
        /* primera linea de estado */
        pr("--- ");
        for (i = 0; i < bodyn && httpbuf[i] != '\r' && i < 60; i++) { char c[2] = { (char)httpbuf[i], 0 }; pr(c); }
        pr(" ---\n");
        /* imprime el cuerpo (hasta ~4 KB para no inundar la consola) */
        {
            int shown = bodyn - hs, lim = shown > 4096 ? 4096 : shown, j;
            for (j = 0; j < lim; j++) { char c[2] = { (char)httpbuf[hs + j], 0 }; pr(c); }
            if (shown > lim) { pr("\n[...]\n"); }
        }
        pr("\n("); prd((u32)(bodyn - hs)); pr(" bytes de cuerpo, "); prd((u32)bodyn); pr(" en total)\n");
    }
    return 0;
}

/* ================================================================= BNM (BOS Net Manager) ============
 * La red pasa por aquí: primero intenta con BN; si BN no da servicio (sin tarjeta, sin DHCP, o no pudo con la
 * petición), pasa a iPXE (NET.BIN) de reserva; si tampoco, da "SIN CONEXION - Cable o Red?". */
#define MBOX_ADDR  0xB100000u
#define LIST_ADDR  0xB000000u
#define APP_BASE   0x9000000u
#define LIST_MAX   0x100000u
#define APP_MAX    0x2000000u
#define MBOX_MAGIC 0x48545342u                      /* 'BSTH' (el mismo buzón que usa PKG) */
struct mbox { u32 magic, app_len, list_len, spare; };

/* reserva: iPXE baja la URL y la deja con bosstash en LIST_ADDR (label "list") o APP_BASE (label "app").
 * 0 = lo logró. Si display, además lo muestra. */
static int ipxe_run(const char *label, const char *url, int display)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    char *args = (char *)K->args; int i = 0, j;
    m->magic = 0; m->list_len = 0; m->app_len = 0;
    { const char *s = "dhcp;imgfetch -n bnm "; for (j = 0; s[j] && i < 158; j++) args[i++] = s[j]; }
    for (j = 0; url[j] && i < 158; j++) args[i++] = url[j];
    { const char *s = ";bosstash bnm "; for (j = 0; s[j] && i < 158; j++) args[i++] = s[j]; }
    for (j = 0; label[j] && i < 158; j++) args[i++] = label[j];
    args[i] = 0;
    if (K->exec("NET.APP") < 0) return 1;            /* no está NET.APP/NET.BIN */
    if (m->magic != MBOX_MAGIC) return 1;
    { u32 n = ieq(label, "app") ? m->app_len : m->list_len;
      if (n == 0) return 1;
      if (display) { const char *p = (const char *)(unsigned long)LIST_ADDR; u32 k, lim = n > 4096 ? 4096 : n;
          pr("--- iPXE ---\n");
          for (k = 0; k < lim; k++) { char c[2] = { p[k], 0 }; pr(c); }
          if (n > lim) pr("\n[...]\n");
          pr("\n("); prd(n); pr(" bytes)\n"); }
    }
    return 0;
}

/* modo gestor que entrega a memoria (para PKG/FORO/COSMOS): baja la URL con BN y, si no, con iPXE, y la deja en
 * LIST_ADDR/APP_BASE con el buzón 'BSTH' igual que bosstash. 0 = lo logró (por quien sea). */
/* la zona fija 0x9000000 (APP_BASE) tiene candado en el kernel (kapi 18, RAM_TIENDA). BN escribe ahi por encargo de
 * quien lo llama: PKG, FORO o IA ya la tienen tomada mientras esperan a BN. Si esta libre (BNM desde BASIC), BN la toma
 * mientras dura; si la tiene un programa (un .BIN de los de antes con su ventana), NO escribe encima. */
static int zona_took;
static int zona_ok(void)
{
    const char *o;
    if (K->ver < 18 || !K->ram) return 1;
    o = (const char *)(unsigned long)K->ram(RAM_TIENDA, 0, TND_OWNER, 0);
    if (!o) {
        if (!K->ram(RAM_TIENDA, 0, TND_TAKE, "BN")) return 0;
        zona_took = 1;
        return 1;
    }
    if (ieq(o, "PKG") || ieq(o, "FORO") || ieq(o, "IA") || ieq(o, "BN")) return 1;
    pr("BNM: la memoria donde se deja lo bajado (0x9000000) la usa "); pr(o); pr(": no escribo encima.\n");
    return 0;
}
static void zona_free(void)
{
    if (zona_took) { K->ram(RAM_TIENDA, 0, TND_FREE, "BN"); zona_took = 0; }
}

static int bnm_stash(const char *label, const char *url)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    int is_app = ieq(label, "app");
    u8 *target = (u8 *)(unsigned long)(is_app ? APP_BASE : LIST_ADDR);
    u32 cap = is_app ? APP_MAX : LIST_MAX;
    int ok = 0;
    m->magic = 0; m->list_len = 0; m->app_len = 0;
    if (is_app && !zona_ok()) return 1;
    if (nic_init() == 0) {
        if (do_dhcp() == 0) {
            int status = 0, bs = 0, tot = 0;
            if (http_fetch(url, &status, &bs, &tot) == 0 && status >= 200 && status < 400 && tot > bs) {
                u32 blen = (u32)(tot - bs); if (blen > cap) blen = cap;
                memcpy(target, httpbuf + bs, blen);
                m->magic = MBOX_MAGIC; if (is_app) m->app_len = blen; else m->list_len = blen;
                ok = 1;
                pr("[BNM: "); prd(blen); pr(" bytes por BN]\n");
            } else { pr("BNM: BN no pudo con esta peticion (codigo "); prd((u32)status); pr(cert_malo ? ")\n" : "); paso a iPXE ...\n"); }
        } else pr("BNM: BN sin servicio (sin DHCP); paso a iPXE ...\n");
        net_free();
    } else pr("BNM: sin tarjeta para BN; paso a iPXE ...\n");
    if (ok) return 0;
    if (cert_malo) { pr("BNM: no lo intento por iPXE: el problema es el certificado, no la red.\n"); return 1; }
    if (ipxe_run(label, url, 0) == 0) { pr("[BNM: servido por iPXE (reserva)]\n"); return 0; }
    pr("\nSIN CONEXION - Cable o Red?\n");
    return 1;
}

/* reserva para subir: iPXE manda el cuerpo que esta en APP_BASE con bospost */
static int ipxe_post(const char *url)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    char *args = (char *)K->args; int i = 0, j;
    u32 blen = m->spare;                              /* PKG/FORO dejan aqui el tamano del cuerpo */
    m->magic = 0; m->list_len = 0; m->app_len = 0; m->spare = blen;
    { const char *s = "dhcp;bospost "; for (j = 0; s[j] && i < 158; j++) args[i++] = s[j]; }
    for (j = 0; url[j] && i < 158; j++) args[i++] = url[j];
    args[i] = 0;
    if (K->exec("NET.APP") < 0) return 1;
    if (m->magic != MBOX_MAGIC || m->list_len == 0) return 1;
    return 0;
}

/* modo gestor para SUBIR: el cuerpo ya esta en APP_BASE y su tamano en el buzon (m->spare).
 * Lo manda por POST con BN y, si no puede, con iPXE. La respuesta queda en LIST_ADDR. 0 = lo logro. */
static int bnm_post(const char *url)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    const u8 *body = (const u8 *)(unsigned long)APP_BASE;
    u32 blen = m->spare;
    int ok = 0;
    if (!blen) { pr("BNM: no hay nada que subir\n"); return 1; }
    if (!zona_ok()) return 1;
    m->magic = 0; m->list_len = 0; m->app_len = 0;
    if (nic_init() == 0) {
        if (do_dhcp() == 0) {
            int status = 0, bs = 0, tot = 0;
            if (http_req("POST", url, body, (int)blen, &status, &bs, &tot) == 0 && status >= 200 && status < 400) {
                u32 rl = (u32)(tot - bs); if (rl > LIST_MAX) rl = LIST_MAX;
                memcpy((u8 *)(unsigned long)LIST_ADDR, httpbuf + bs, rl);
                m->magic = MBOX_MAGIC; m->list_len = rl ? rl : 1;
                ok = 1;
                pr("[BNM: subido por BN, respuesta de "); prd(rl); pr(" bytes]\n");
            } else { pr("BNM: BN no pudo subir (codigo "); prd((u32)status); pr(cert_malo ? ")\n" : "); paso a iPXE ...\n"); }
        } else pr("BNM: BN sin servicio (sin DHCP); paso a iPXE ...\n");
        net_free();
    } else pr("BNM: sin tarjeta para BN; paso a iPXE ...\n");
    if (ok) return 0;
    if (cert_malo) { pr("BNM: no lo intento por iPXE: el problema es el certificado, no la red.\n"); return 1; }
    m->spare = blen;                                  /* iPXE lo necesita intacto */
    if (ipxe_post(url) == 0) { pr("[BNM: subido por iPXE (reserva)]\n"); return 0; }
    pr("\nSIN CONEXION - Cable o Red?\n");
    return 1;
}

/* modo raw para programas (NetSurf): "@bnm raw 0x<direccion>" con un struct bnraw (ver bnraw.h) */
static u64 hexval(const char *a)
{
    u64 v = 0;
    if (a[0] == '0' && (a[1] == 'x' || a[1] == 'X')) a += 2;
    for (; *a; a++) {
        int d = *a >= '0' && *a <= '9' ? *a - '0' : *a >= 'a' && *a <= 'f' ? *a - 'a' + 10 : *a >= 'A' && *a <= 'F' ? *a - 'A' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + (u64)d;
    }
    return v;
}

/* Reserva de iPXE para el modo raw. Hasta ahora el modo raw era "solo BN": si BN no daba servicio, el
 * programa que lo usa (NetSurf, COSMOS, el anillo 3 por el syscall 402) se quedaba sin red aunque iPXE si
 * pudiera con la peticion, mientras que PKG y FORO si tenian reserva. Ahora todos pasan por la misma.
 * El resultado se copia al buffer del PROGRAMA, asi que la zona fija de bosstash es solo un sitio de paso
 * y no se queda ocupada despues de la llamada (es lo que hacia que dos ventanas se pisaran). */
static int raw_ipxe(struct bnraw *r)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    const char *url = (const char *)(unsigned long)r->url;
    u32 n;
    if (!url || !r->buf || !r->cap)
        return 1;
    if (r->method && ieq((const char *)(unsigned long)r->method, "POST")) {
        if (!r->body || !r->bodylen || r->bodylen > APP_MAX || !zona_ok())
            return 1;
        memcpy((u8 *)(unsigned long)APP_BASE, (const u8 *)(unsigned long)r->body, r->bodylen);
        m->spare = r->bodylen;
        if (ipxe_post(url))
            return 1;
    } else if (ipxe_run("list", url, 0))
        return 1;
    n = m->list_len;
    if (!n)
        return 1;
    if (n > r->cap) { n = r->cap; r->err = BNRAW_SMALL; } else r->err = BNRAW_OK;
    memcpy((u8 *)(unsigned long)r->buf, (const u8 *)(unsigned long)LIST_ADDR, n);
    r->len = n;
    r->hdrlen = 0;                       /* iPXE entrega el cuerpo ya sin cabeceras */
    r->status = 200;
    return 0;
}

/* Sockets de ring 3 (user.c): method "TCP" con url "tcp://host:puerto" o "tls://host:puerto". Conecta, manda los
 * bodylen bytes de body tal cual (cifrados si es tls://) y recibe hasta que el servidor cierra (o se llena buf, o
 * 20 s sin nada). Es pregunta-respuesta: sirve para HTTP con "Connection: close", gopher, whois... no para un chat.
 * Deja len = lo recibido, hdrlen = 0, status = 0. */
static int raw_tcp(struct bnraw *r)
{
    const char *u = (const char *)(unsigned long)r->url;
    char host[128];
    int i = 0, tls = 0, got = 0, n;
    u16 port = 0;
    u32 ip;
    u8 *out = (u8 *)(unsigned long)r->buf;
    if (istarts(u, "tcp://")) u += 6;
    else if (istarts(u, "tls://")) { u += 6; tls = 1; }
    else return 1;
    while (u[i] && u[i] != ':' && i < 127) { host[i] = u[i]; i++; }
    host[i] = 0;
    if (u[i] != ':') return 1;
    for (i++; u[i] >= '0' && u[i] <= '9'; i++) port = (u16)(port * 10 + (u[i] - '0'));
    if (!host[0] || !port || !(ip = host_ip(host))) return 1;
    if (tcp_connect(ip, port)) return 1;
    if (tls) {
        tlsc.log = pr;
        load_roots();
        if (rootlen) tls_trust(&tlsc, rootp, rootlen);
        tlsc.excep = excepciones();
        tlsc.ahora = K->ver >= 25 && K->net_state ? (u32)K->net_state(11, 0) : 0;      /* hora UTC, para las fechas */
        tls_seed(K->seed() ^ (K->ms() << 11) ^ ((u32)mac[5] << 3) ^ (u32)mac[4]);
        { int hr = tls_connect(&tlsc, 0, io_send, io_recv, host); if (hr) { tcp_close(); cert_malo = hr == -2; return 1; } }
    }
    if (r->body && r->bodylen) {
        const u8 *b = (const u8 *)(unsigned long)r->body;
        if (tls ? tls_write(&tlsc, b, (int)r->bodylen) : tcp_stream_write(b, (int)r->bodylen)) { tcp_close(); return 1; }
    }
    while ((u32)got < r->cap && !raw_stop) {
        n = tls ? tls_read(&tlsc, out + got, (int)(r->cap - (u32)got)) : tcp_stream_read(out + got, (int)(r->cap - (u32)got));
        if (n <= 0) break;
        got += n;
        bar("Bajando", (u32)got, 0, 0);
    }
    tcp_close();
    r->len = (u32)got; r->hdrlen = 0; r->status = 0;
    r->err = (u32)got >= r->cap ? BNRAW_SMALL : BNRAW_OK;
    return 0;
}

/* ---- una conexion TCP que se queda abierta entre llamadas (0007: IRC, telnet, chat...) ----
 * BN se vuelve a cargar en cada llamada y pierde sus variables, asi que el estado de la conexion se guarda en el
 * banco de la tarjeta (que sigue andando entre llamadas, ver nicst) y se repone en cada una. Metodos de bnraw:
 *   TCP-ABRE   url "tcp://host:puerto": conecta (cierra antes la que hubiera). Una sola a la vez.
 *   TCP-MANDA  body/bodylen: lo manda y espera el ACK de cada trozo (hasta 3 reintentos); lo que llegue mientras
 *              se guarda para el siguiente TCP-LEE.
 *   TCP-LEE    lo que haya llegado va a buf (hasta cap); bodylen = cuantos ms esperar si todavia no hay nada.
 *              status: 0 abierta, 1 el otro cerro (despues de estos datos), 2 se corto (RST) o no hay conexion.
 *   TCP-CIERRA la cierra.
 * Sin TLS (para eso sigue la ida y vuelta de "TCP" con tls://). */
#define SES_OFF   0x150000u                          /* despues de las raices de TLS (BNC_ROOTS), antes de httpbuf */
#define SES_MAGIC 0x56504354u                        /* 'TCPV' */
#define SES_PEND  0x10000                            /* lo que llego mientras se esperaba un ACK */
struct sesion { u32 magic, peer, lport, rport, snd, rcv; int state; u32 npend; u8 pend[SES_PEND]; };
static struct sesion *ses(void) { return (struct sesion *)(unsigned long)(net_bank + SES_OFF); }
static int ses_carga(void)
{
    struct sesion *s = ses();
    if (s->magic != SES_MAGIC) return 1;
    t_peer = s->peer; t_lport = s->lport; t_rport = s->rport; t_snd = s->snd; t_rcv = s->rcv; t_state = s->state;
    sb_len = sb_pos = 0;
    return 0;
}
static void ses_guarda(void)
{
    struct sesion *s = ses();
    s->magic = SES_MAGIC; s->peer = t_peer; s->lport = t_lport; s->rport = t_rport;
    s->snd = t_snd; s->rcv = t_rcv; s->state = t_state;
}
/* un segmento ya leido por tcp_in: datos en orden a la sesion (o a out), FIN, RST. Devuelve los bytes de datos */
static int ses_segmento(int sl, u8 *out, u32 cap, u32 *got)
{
    struct sesion *s = ses();
    int thl = (tcpseg[12] >> 4) * 4, dn = sl - thl;
    u8 fl = tcpseg[13];
    u32 seq = rd32(tcpseg + 4);
    if (fl & 0x04) { t_state = 0; return 0; }                   /* RST */
    if (dn > 0 && seq == t_rcv) {
        u32 lugar = out ? cap - *got : SES_PEND - s->npend;
        if ((u32)dn > lugar) dn = (int)lugar;                   /* no cabe: lo demas lo vuelve a mandar el otro */
        if (dn <= 0) return 0;
        if (out) { memcpy(out + *got, tcpseg + thl, dn); *got += (u32)dn; }
        else { memcpy(s->pend + s->npend, tcpseg + thl, dn); s->npend += (u32)dn; }
        t_rcv += (u32)dn;
        if ((fl & 0x01) && dn == sl - thl) { t_rcv += 1; t_state = 2; }
        tcp_out(0x10, 0, 0, 0);
        return dn;
    }
    if (dn > 0) { tcp_out(0x10, 0, 0, 0); return 0; }            /* fuera de orden: re-ACK */
    if ((fl & 0x01) && seq == t_rcv && t_state == 1) { t_rcv += 1; t_state = 2; tcp_out(0x10, 0, 0, 0); }
    return 0;
}
static int host_puerto(const char *u, char *host, u16 *port)      /* "tcp://host:puerto" */
{
    int i = 0;
    *port = 0;
    if (!istarts(u, "tcp://")) return 1;
    u += 6;
    while (u[i] && u[i] != ':' && i < 127) { host[i] = u[i]; i++; }
    host[i] = 0;
    if (u[i] != ':') return 1;
    for (i++; u[i] >= '0' && u[i] <= '9'; i++) *port = (u16)(*port * 10 + (u[i] - '0'));
    return !host[0] || !*port;
}
static int raw_sesion(struct bnraw *r, const char *m)
{
    struct sesion *s = ses();
    r->len = 0; r->hdrlen = 0; r->status = 0; r->err = BNRAW_OK;
    if (ieq(m, "TCP-ABRE")) {
        char host[128];
        u16 port;
        u32 ip;
        if (!ses_carga() && t_state == 1) tcp_close();
        s->magic = 0;
        if (host_puerto((const char *)(unsigned long)r->url, host, &port) || !(ip = host_ip(host))) return 1;
        if (tcp_connect(ip, port)) return 1;
        s->npend = 0;
        ses_guarda();
        return 0;
    }
    if (ses_carga()) { r->status = 2; return 0; }               /* no hay conexion */
    if (ieq(m, "TCP-CIERRA")) {
        if (t_state == 1) tcp_close();
        s->magic = 0;
        return 0;
    }
    if (ieq(m, "TCP-MANDA")) {
        const u8 *b = (const u8 *)(unsigned long)r->body;
        u32 off = 0;
        if (t_state != 1) { r->status = t_state == 2 ? 1 : 2; ses_guarda(); return 0; }
        while (off < r->bodylen && t_state == 1) {
            u32 c = r->bodylen - off, base = t_snd;
            int intento, sl;
            if (c > 1400) c = 1400;
            for (intento = 0; intento < 4; intento++) {
                u32 t0 = K->ms();
                t_snd = base;
                if (tcp_out(0x18, b + off, (int)c, 0)) return 1;
                t_snd = base + c;
                while (K->ms() - t0 < 400 && t_state != 0) {    /* el ACK (y si de paso llegan datos, se guardan) */
                    if (!tcp_in(50, &sl)) continue;
                    ses_segmento(sl, 0, 0, 0);
                    if ((tcpseg[13] & 0x10) && (int)(rd32(tcpseg + 8) - t_snd) >= 0) break;
                }
                if ((tcpseg[13] & 0x10) && (int)(rd32(tcpseg + 8) - t_snd) >= 0) break;
            }
            off += c;
        }
        r->len = off;
        r->status = t_state == 1 ? 0 : t_state == 2 ? 1 : 2;
        ses_guarda();
        return 0;
    }
    if (ieq(m, "TCP-LEE")) {
        u8 *out = (u8 *)(unsigned long)r->buf;
        u32 got = 0, t0 = K->ms(), espera = r->bodylen;
        int sl;
        if (s->npend) {                                         /* lo que llego mientras se esperaba un ACK */
            got = s->npend > r->cap ? r->cap : s->npend;
            memcpy(out, s->pend, got);
            { u32 i; for (i = got; i < s->npend; i++) s->pend[i - got] = s->pend[i]; }
            s->npend -= got;
        }
        while (got < r->cap && t_state == 1) {
            u32 w = got ? 15 : (K->ms() - t0 < espera ? espera - (K->ms() - t0) : 1);
            if (!tcp_in(w ? w : 1, &sl)) break;
            ses_segmento(sl, out, r->cap, &got);
        }
        r->len = got;
        r->status = (t_state == 1 || s->npend) ? 0 : t_state == 2 ? 1 : 2;
        ses_guarda();
        return 0;
    }
    return 1;
}

static int bnm_raw(const char *a)
{
    struct bnraw *r = (struct bnraw *)(unsigned long)hexval(a);
    int status = 0, bs = 0, tot = 0, rc;
    if (!r || r->magic != BNRAW_MAGIC || r->size < BNRAW_SIZE_V1 || !r->buf || !r->url) return 1;
    u32 t0 = K->ms(), t1;
    quiet = 1;
    raw_stop = 0;
    if (r->size >= sizeof *r && r->prog) {           /* el programa quiere que le cuente el avance */
        raw_prog = (int (*)(void *, int, unsigned, unsigned, int))(unsigned long)r->prog;
        raw_proguser = (void *)(unsigned long)r->proguser;
    } else { raw_prog = 0; raw_proguser = 0; }
    r->len = 0; r->hdrlen = 0; r->status = 0;
    if (nic_resume(r->nicbank)) {
        if (r->nicbank) { K->ram(RAM_FREE, r->nicbank, 0, 0); r->nicbank = 0; }   /* el banco viejo ya no sirve */
        r->gwmac_ok = 0;                             /* tarjeta reiniciada: la cache de ARP puede no valer */
        if (nic_init()) {                        /* sin tarjeta para BN: que lo intente iPXE */
            if (raw_ipxe(r) == 0) return 0;
            r->err = BNRAW_NONIC; return 1;
        }
        r->nicbank = net_bank;
        ((struct sesion *)(unsigned long)(net_bank + SES_OFF))->magic = 0;   /* banco nuevo: sin conexion abierta */
        bc_use(1);
    } else bc_use(0);
    r->ms_nic = K->ms() - t0;
    if (r->ip) {
        my_ip = r->ip; my_mask = r->mask; my_gw = r->gw; my_dns = r->dns;
        gw_known = r->gwmac_ok;
        if (gw_known) memcpy(gw_mac, r->gwmac, 6);
    }
    else if (do_dhcp()) {                        /* BN sin servicio (sin DHCP / sin enlace) */
        nic_save();
        if (raw_ipxe(r) == 0) return 0;
        r->err = BNRAW_NODHCP; return 1;
    }
    r->ip = my_ip; r->mask = my_mask; r->gw = my_gw; r->dns = my_dns;
    if (r->method && (ieq((const char *)(unsigned long)r->method, "TCP") || ieq((const char *)(unsigned long)r->method, "DNS") ||
                      istarts((const char *)(unsigned long)r->method, "TCP-"))) {
        const char *met = (const char *)(unsigned long)r->method;
        int dns = ieq(met, "DNS");
        t1 = K->ms();
        if (istarts(met, "TCP-")) {
            rc = raw_sesion(r, met);
            if (rc) r->err = BNRAW_FAIL;
        } else if (dns) {                                   /* url = el nombre; la IP (orden de red) va en status */
            u32 ip = host_ip((const char *)(unsigned long)r->url);
            r->status = (int)ip; r->len = 0; r->hdrlen = 0;
            rc = ip ? 0 : 1;
            r->err = ip ? BNRAW_OK : BNRAW_FAIL;
        } else {
            rc = raw_tcp(r);
            if (rc) r->err = BNRAW_FAIL;
        }
        if (gw_known) { memcpy(r->gwmac, gw_mac, 6); r->gwmac_ok = 1; }
        r->ms_http = K->ms() - t1;
        r->ms_total = K->ms() - t0;
        nic_save();
        return rc;
    }
    req_ctype = r->ctype ? (const char *)(unsigned long)r->ctype : 0;
    t1 = K->ms();
    rc = http_req(r->method ? (const char *)(unsigned long)r->method : "GET", (const char *)(unsigned long)r->url,
                  r->body ? (const u8 *)(unsigned long)r->body : 0, (int)r->bodylen, &status, &bs, &tot);
    req_ctype = 0;
    if (gw_known) { memcpy(r->gwmac, gw_mac, 6); r->gwmac_ok = 1; }
    r->ms_http = K->ms() - t1;
    r->ms_total = K->ms() - t0;
    if (rc || tot <= 0) {                        /* BN no pudo con esta peticion (TLS, timeout...) */
        nic_save();
        if (cert_malo) { r->err = BNRAW_CERT; return 1; }
        if (raw_ipxe(r) == 0) return 0;
        r->err = BNRAW_FAIL; return 1;
    }
    r->status = status;
    r->hdrlen = (u32)bs;
    r->len = (u32)tot > r->cap ? r->cap : (u32)tot;
    r->err = (u32)tot > r->cap ? BNRAW_SMALL : BNRAW_OK;
    memcpy((u8 *)(unsigned long)r->buf, httpbuf, r->len);
    nic_save();                                      /* la tarjeta sigue andando para la proxima */
    return 0;
}

/* "@bnm raw-close 0x<struct>": apaga la tarjeta que dejo el modo raw y devuelve su banco */
static int bnm_raw_close(const char *a)
{
    struct bnraw *r = (struct bnraw *)(unsigned long)hexval(a);
    quiet = 1;
    if (!r || r->magic != BNRAW_MAGIC || r->size < BNRAW_SIZE_V1 || !r->nicbank) return 1;
    if (nic_resume(r->nicbank) == 0) nic_stop();
    K->ram(RAM_FREE, r->nicbank, 0, 0);
    r->nicbank = 0; r->ip = 0; r->gwmac_ok = 0;
    return 0;
}

static int bnm(const char *cmd)
{
    char url[256]; int i; const char *u = cmd;
    if (istarts(u, "get")) { u += 3; while (*u == ' ') u++; }
    if (!*u) { pr("BNM: falta la URL\n"); return 1; }
    for (i = 0; u[i] && i < 255; i++) url[i] = u[i];   /* copia: K->args se reescribe en el fallback */
    url[i] = 0;

    pr("BNM (BOS Net Manager): probando BN ...\n");
    if (nic_init() == 0) {
        pr("  BN: tarjeta e1000, MAC IMBOS "); prmac(mac); pr("\n");
        if (do_dhcp() == 0) {
            pr("  DHCP: "); prip(my_ip); pr("\n");
            if (do_get(url) == 0) { net_free(); pr("[BNM: servido por BN]\n"); return 0; }
            if (cert_malo) { net_free(); return 1; }
            pr("BNM: BN no pudo con esta petición; paso a iPXE (reserva) ...\n");
        } else pr("BNM: BN sin servicio (sin DHCP / sin enlace); paso a iPXE (reserva) ...\n");
        net_free();
    } else pr("BNM: no hay tarjeta e1000 para BN; paso a iPXE (reserva) ...\n");

    if (ipxe_run("list", url, 1) == 0) { pr("[BNM: servido por iPXE (reserva)]\n"); return 0; }
    pr("\nSIN CONEXION - Cable o Red?\n");
    return 1;
}

/* ================================================================= entrada ============ */
/* BN "confiar host[:puerto]": ensena la huella del certificado y, si dices que si, la guarda. BN "olvidar host": la quita. */
static int exc_escribe(const char *host, const u8 *huella)     /* reescribe el archivo sin ese host, y lo agrega si hay huella */
{
    static char o[EXC_MAX]; const char *p = excepciones(); int n = 0, i, quito = 0;
    while (*p) {
        const char *q = p; int k = 0;
        while (q[k] && q[k] != ' ' && q[k] != '\n' && lower(q[k]) == lower(host[k])) k++;
        if (!host[k] && q[k] == ' ') { quito = 1; while (*p && *p != '\n') p++; if (*p) p++; continue; }
        while (*p && *p != '\n' && n < EXC_MAX - 2) o[n++] = *p++;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        if (n && o[n - 1] != '\n') o[n++] = '\n';
    }
    if (huella) {
        if (n > EXC_MAX - 220) { pr("BN: la lista esta llena\n"); return -1; }
        for (i = 0; host[i]; i++) o[n++] = lower(host[i]);
        o[n++] = ' ';
        for (i = 0; i < 64; i++) o[n++] = "0123456789abcdef"[huella[i / 2] >> (i & 1 ? 0 : 4) & 15];
        o[n++] = '\n';
    } else if (!quito) return 1;
    if (!K->fsop) return -1;
    return K->fsop(FSOP_WRITE, exc_ruta, o, (unsigned long long)n, 0) ? -1 : 0;
}
static void do_confiar(const char *a)
{
    char host[128]; int i = 0, k; u16 port = 443; u32 ip;
    if (istarts(a, "https://")) a += 8;
    while (*a && *a != ':' && *a != '/' && *a != ' ' && i < 127) host[i++] = *a++;
    host[i] = 0;
    if (*a == ':') for (port = 0, a++; *a >= '0' && *a <= '9'; a++) port = (u16)(port * 10 + (*a - '0'));
    if (!host[0] || !port) { pr("BN: 'confiar' necesita un servidor: BN \"confiar miserver.local:8443\"\n"); return; }
    ip = host_ip(host);
    if (!ip) { pr("BN: no resolvio "); pr(host); pr("\n"); return; }
    load_roots();
    if (!rootlen) { pr("BN: sin ROOTS.DER no se revisa ningun certificado; no hace falta\n"); return; }
    if (tcp_connect(ip, port)) { pr("BN: no pude conectar (TCP)\n"); return; }
    tlsc.log = pr;
    tls_trust(&tlsc, rootp, rootlen);
    tlsc.excep = 0;
    tlsc.ahora = K->ver >= 25 && K->net_state ? (u32)K->net_state(11, 0) : 0;
    tls_seed(K->seed() ^ (K->ms() << 11) ^ ((u32)mac[5] << 3) ^ (u32)mac[4]);
    tlsc.firma_ok = 0; tlsc.verified = 0;
    tls_connect(&tlsc, 0, io_send, io_recv, host);
    tcp_close();
    if (tlsc.verified == 1) { pr("BN: ese certificado ya es de fiar; no hace falta aceptarlo\n"); return; }
    if (!tlsc.firma_ok) { pr("BN: no pude comprobar que el servidor sea el dueno del certificado; no lo acepto\n"); return; }
    pr("\nCERTIFICADO DE "); pr(host); pr("\nHUELLA SHA-256:");
    for (i = 0; i < 32; i++) {
        char h[4] = { ' ', "0123456789ABCDEF"[tlsc.huella[i] >> 4], "0123456789ABCDEF"[tlsc.huella[i] & 15], 0 };
        if (i % 16 == 0) pr("\n ");
        pr(h);
    }
    pr("\n\nCOMPARALA CON LA DE TU SERVIDOR: openssl x509 -in cert.pem -noout -fingerprint -sha256\n"
       "SI NO ES IGUAL, ALGUIEN PUEDE ESTAR EN MEDIO. ACEPTARLO? (S/N) ");
    for (;;) {
        k = K->poll();
        if (k == 's' || k == 'S') break;
        if (k == 'n' || k == 'N' || k == 27 || (K->esc && K->esc())) { pr("N\nNO SE GUARDO\n"); return; }
        K->sleep(20);
    }
    pr("S\n");
    pr(exc_escribe(host, tlsc.huella) ? "NO SE PUDO GUARDAR EN EL DISCO\n" : "GUARDADO EN /ETC/TLS.CFG\n");
}

int mod_main(const struct kapi *k)
{
    const char *a;
    K = k;
    a = K->args ? K->args : "";
    while (*a == ' ') a++;

    if (istarts(a, "@bnm")) {
        a += 4; while (*a == ' ') a++;
        if (istarts(a, "fetch")) {                   /* modo para apps: "@bnm fetch <label> <url>" -> memoria */
            char label[8]; int n = 0;
            a += 5; while (*a == ' ') a++;
            while (*a && *a != ' ' && n < 7) label[n++] = *a++;
            label[n] = 0;
            while (*a == ' ') a++;
            { int r = bnm_stash(label, a); zona_free(); return r; }
        }
        if (istarts(a, "raw-close")) {
            a += 9; while (*a == ' ') a++;
            return bnm_raw_close(a);
        }
        if (istarts(a, "raw")) {                     /* programas: "@bnm raw 0x<struct bnraw>" (ver bnraw.h) */
            a += 3; while (*a == ' ') a++;
            { int r = bnm_raw(a); zona_free(); return r; }
        }
        if (istarts(a, "post")) {                    /* subir: "@bnm post <url>" (cuerpo en APP_BASE, tamano en el buzon) */
            a += 4; while (*a == ' ') a++;
            { int r = bnm_post(a); zona_free(); return r; }
        }
        return bnm(a);                                /* modo consola: "@bnm get <url>" -> pantalla */
    }

    if (nic_init()) return 1;
    pr("BN: tarjeta e1000\n  MAC real:  "); prmac(real_mac);
    pr("\n  MAC IMBOS: "); prmac(mac); pr("  (soy BOS)\n");
    if (ieq(a, "mac")) return 0;
    if (istarts(a, "olvidar")) {
        int r; a += 7; while (*a == ' ') a++;
        r = *a ? exc_escribe(a, 0) : 1;
        pr(r > 0 ? "NO ESTABA EN LA LISTA\n" : r ? "NO SE PUDO GUARDAR EN EL DISCO\n" : "OLVIDADO\n");
        net_free(); return 0;
    }

    if (do_dhcp()) { net_free(); return 1; }
    pr("DHCP:\n"); show_cfg();

    if (istarts(a, "ping")) {
        const char *h = a + 4; u32 ip; while (*h == ' ') h++;
        ip = parse_ip(h);
        if (!ip) pr("BN: 'ping' necesita una IP: BN \"ping 10.0.2.2\"\n"); else do_ping(ip);
    } else if (istarts(a, "dns")) {
        const char *h = a + 3; while (*h == ' ') h++;
        if (!*h) pr("BN: 'dns' necesita un nombre: BN \"dns ejemplo.com\"\n");
        else { u32 ip = dns_resolve(h); pr(h); pr(" -> "); if (ip) { prip(ip); pr("\n"); } else pr("(no resolvio)\n"); }
    } else if (istarts(a, "confiar")) {
        const char *h = a + 7; while (*h == ' ') h++;
        do_confiar(h);
    } else if (istarts(a, "get") || istarts(a, "http")) {
        const char *u = a + (istarts(a, "http") && !istarts(a, "get") ? 0 : 3);
        while (*u == ' ') u++;
        if (!*u) pr("BN: 'get' necesita una URL: BN \"get http://10.0.2.2:8080/\"\n");
        else do_get(u);
    }

    net_free();
    return 0;
}
