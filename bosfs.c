/* bosfs.c - BOSFS, el sistema de archivos de BASIC-OS (ver bosfs.h y docs/BOSFS.md). GPL-2.0-or-later. */
#ifdef BFS_HOST
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#else
#include "kernel.h"
#endif
#include "bosfs.h"

/* El kernel de 32 bits solo lleva la parte que lee (no cabe mas): sin mapas, sin escribir y sin atributos. */
#if !defined(__x86_64__) && !defined(BFS_HOST)
#define BOSFS_RO
#endif

typedef bos_u8 B;
typedef bos_u16 W;
typedef bos_u32 D;
typedef bos_u64 Q;

#define BS   BOSFS_BS
#define GB   BOSFS_GB
#define GI   BOSFS_GI
#define META BOSFS_GMETA
#define IPB  8u                             /* inodos por bloque */
#define TRY(x) do { int r_ = (x); if (r_) return r_; } while (0)

#ifndef BOSFS_RO
const char *bosfs_strerror(int e)
{
    static const char *const t[] = { "bien", "error del disco", "no existe", "no es un volumen BOSFS", "no hay espacio",
        "ya existe", "no es una carpeta", "es una carpeta", "la carpeta no esta vacia", "nombre no valido",
        "operacion demasiado grande", "no se puede (raiz o en uso)", "solo lectura", "metadatos danados",
        "no tiene ese atributo" };
    return e <= 0 && e >= -14 ? t[-e] : "error";
}
#endif
/* ---- CRC32C ---- */
static D crc_t[256];
static D crc(D c, const void *p, Q n)
{
    const B *b = p;
    if (!crc_t[1]) {
        D i, k, x;
        for (i = 255; i; i--) {             /* al reves: crc_t[1] es el ultimo que se llena */
            for (x = i, k = 0; k < 8; k++) x = x & 1 ? x >> 1 ^ 0x82F63B78u : x >> 1;
            crc_t[i] = x;
        }
    }
    c = ~c;
    while (n--) c = crc_t[(c ^ *b++) & 255] ^ c >> 8;
    return ~c;
}
static D sb_sum(const struct bosfs_super *s) { return crc(0, s, 252); }
#ifndef BOSFS_RO
static D gr_sum(const struct bosfs_group *g) { return crc(0, g, 60); }
#endif
static D ino_sum(const struct bosfs_inode *in)
{
    static const D cero = 0;                /* el campo sum cuenta como 0 */
    D c = crc(0, in, 60);
    c = crc(c, &cero, 4);
    return crc(c, (const B *)in + 64, 448);
}

/* ---- bloques y la operacion en curso ---- */
static int blk_rd(struct bosfs *v, Q b, void *p) { return v->rd(v->ctx, b * BOSFS_SPB, BOSFS_SPB, p) ? BOSFS_EIO : 0; }
#ifndef BOSFS_RO
static int blk_wr(struct bosfs *v, Q b, const void *p) { return v->wr(v->ctx, b * BOSFS_SPB, BOSFS_SPB, p) ? BOSFS_EIO : 0; }
static int flush(struct bosfs *v) { return v->flush && v->flush(v->ctx) ? BOSFS_EIO : 0; }
#endif
static B *tx_at(struct bosfs *v, Q b)
{
    D i;
    for (i = 0; i < v->ntx; i++)
        if (v->txblk[i] == b) return v->tx + (Q)i * BS;
    return 0;
}
static int meta_rd(struct bosfs *v, Q b, void *p)
{
    B *t = tx_at(v, b);
    if (!t) return blk_rd(v, b, p);
    memcpy(p, t, BS);
    return 0;
}
#ifndef BOSFS_RO
static int meta_wr(struct bosfs *v, Q b, const void *p)
{
    B *t = tx_at(v, b);
    if (!t) {
        if (v->ntx >= BOSFS_TXMAX) return BOSFS_E2BIG;
        t = v->tx + (Q)v->ntx * BS;
        v->txblk[v->ntx++] = b;
    }
    memcpy(t, p, BS);
    return 0;
}
#endif
static void olvidar(struct bosfs *v) { v->ntx = 0; v->txdata = 0; v->bbg = 0; v->xbno = 0; v->alen = 0; }
#ifndef BOSFS_RO
static int empezar(struct bosfs *v)
{
    if (v->ro) return BOSFS_EROFS;
    olvidar(v);
    return 0;
}
static void tx_abort(struct bosfs *v)
{
    struct bosfs_super s;
    olvidar(v);
    if (blk_rd(v, 0, v->b1)) { v->ro = 5; return; }
    memcpy(&s, v->b1, sizeof s);
    if (memcmp(s.magic, "BOSFS-02", 8) || s.sum != sb_sum(&s)) { v->ro = 5; return; }
    v->sb = s;
}
#endif
/* ---- grupos ---- */
static Q gstart(D g) { return (Q)g * GB; }
#ifndef BOSFS_RO
static D gfirst(D g) { return g ? META : META + BOSFS_JBLOCKS; }    /* primer bloque de datos del grupo */

/* la cabecera del grupo; *g queda con una copia */
static int grp_rd(struct bosfs *v, D n, struct bosfs_group *g)
{
    B *t = tx_at(v, gstart(n) + 1);
    if (n >= v->sb.ngroups) return BOSFS_ECORR;
    if (t) { memcpy(g, t, sizeof *g); return 0; }       /* la de la operacion: su suma se pone al final */
    TRY(blk_rd(v, gstart(n) + 1, v->b1));
    memcpy(g, v->b1, sizeof *g);
    if (memcmp(g->magic, "BGRP", 4) || g->index != n || g->sum != gr_sum(g) || g->nblocks > GB || g->nblocks < gfirst(n))
        return BOSFS_ECORR;
    return 0;
}
static int grp_wr(struct bosfs *v, D n, const struct bosfs_group *g)
{
    memset(v->b1, 0, BS);
    memcpy(v->b1, g, sizeof *g);
    return meta_wr(v, gstart(n) + 1, v->b1);
}
/* el mapa de bloques (cual = 2) o de inodos (3) del grupo queda en v->bb, comprobado */
static int map_rd(struct bosfs *v, D n, const struct bosfs_group *g, D cual)
{
    D id = n * 2 + (cual - 2) + 1;
    Q b = gstart(n) + cual;
    B *t = tx_at(v, b);
    if (t) { memcpy(v->bb, t, BS); v->bbg = id; return 0; }
    if (v->bbg == id) return 0;                         /* ya estaba: sin cambios desde que se leyo */
    v->bbg = 0;
    TRY(blk_rd(v, b, v->bb));
    if (crc(0, v->bb, BS) != (cual == 2 ? g->bmap_sum : g->imap_sum)) return BOSFS_ECORR;
    v->bbg = id;
    return 0;
}
static int bit(const B *m, D i) { return m[i >> 3] >> (i & 7) & 1; }

static int tx_commit(struct bosfs *v)
{
    struct bosfs_jhead *h = (struct bosfs_jhead *)v->b1;
    struct bosfs_group g;
    D i, n, s;
    Q seq;
    if (!v->ntx) return 0;
    v->sb.jseq++;
    v->sb.mtime = v->now;
    v->sb.sum = sb_sum(&v->sb);
    memset(v->b1, 0, BS);
    memcpy(v->b1, &v->sb, sizeof v->sb);
    if (meta_wr(v, 0, v->b1)) { tx_abort(v); return BOSFS_E2BIG; }
    for (i = 0; i < v->ntx; i++) {                      /* las sumas de los mapas que cambiaron, en su cabecera */
        D r = (D)(v->txblk[i] % GB);
        if (r != 2 && r != 3) continue;
        n = (D)(v->txblk[i] / GB);
        if (grp_rd(v, n, &g)) { tx_abort(v); return BOSFS_ECORR; }
        if (r == 2) g.bmap_sum = crc(0, v->tx + (Q)i * BS, BS); else g.imap_sum = crc(0, v->tx + (Q)i * BS, BS);
        if (grp_wr(v, n, &g)) { tx_abort(v); return BOSFS_E2BIG; }
    }
    for (i = 0; i < v->ntx; i++)
        if (v->txblk[i] % GB == 1) {
            struct bosfs_group *p = (struct bosfs_group *)(v->tx + (Q)i * BS);
            p->sum = gr_sum(p);
        }
    /* 1. copias al diario y su cabecera, con una suma de todo: si se corta a la mitad, la suma no cuadra y no paso */
    for (i = 0; i < v->ntx; i++)
        if (blk_wr(v, v->sb.jstart + 1 + i, v->tx + (Q)i * BS)) goto antes;
    if (v->txdata && flush(v)) goto antes;              /* los datos del archivo, antes que la cabecera */
    memset(h, 0, BS);
    memcpy(h->magic, "BOS-JRN2", 8);
    seq = h->seq = v->sb.jseq;
    h->n = v->ntx;
    for (i = 0; i < v->ntx; i++) h->blk[i] = v->txblk[i];
    s = crc(0, &seq, 8);
    s = crc(s, h->blk, (Q)h->n * 8);
    h->sum = crc(s, v->tx, (Q)h->n * BS);
    /* 2. desde aqui la operacion ya paso; si algo falla hay que montar otra vez (y ahi se repite) */
    if (blk_wr(v, v->sb.jstart, h) || flush(v)) goto despues;
    for (i = 0; i < v->ntx; i++)                        /* 3. cada bloque a su lugar; el superbloque (jseq) al final */
        if (v->txblk[i] && blk_wr(v, v->txblk[i], v->tx + (Q)i * BS)) goto despues;
    if (flush(v) || blk_wr(v, 0, tx_at(v, 0)) || flush(v)) goto despues;
    olvidar(v);
    return 0;
antes:
    tx_abort(v);
    return BOSFS_EIO;
despues:
    olvidar(v);
    v->ro = 5;
    return BOSFS_EIO;
}
/* termina una operacion: r = 0 la guarda; si no, la deshace */
static int acabar(struct bosfs *v, int r)
{
    if (!r) return tx_commit(v);
    tx_abort(v);
    return r;
}

/* marca (val 1) o suelta (0) len bloques seguidos de un mismo grupo; comprueba que estuvieran al reves */
static int marcar(struct bosfs *v, Q start, Q len, int val)
{
    struct bosfs_group g;
    D n = (D)(start / GB), o = (D)(start % GB), i;
    if (!len) return 0;
    TRY(grp_rd(v, n, &g));
    if (o < gfirst(n) || o + len > g.nblocks) return BOSFS_ECORR;
    TRY(map_rd(v, n, &g, 2));
    for (i = o; i < o + (D)len; i++) {
        if (bit(v->bb, i) == val) { v->bbg = 0; return BOSFS_ECORR; }
        v->bb[i >> 3] ^= (B)(1u << (i & 7));
    }
    TRY(meta_wr(v, gstart(n) + 2, v->bb));
    if (val) { g.free_blocks -= (D)len; v->sb.free_blocks -= len; }
    else { g.free_blocks += (D)len; v->sb.free_blocks += len; }
    return grp_wr(v, n, &g);
}

/* busca hasta want bloques seguidos: el primer hueco donde quepan o, si no hay, el mas grande de ese grupo */
static int alloc_run(struct bosfs *v, Q want, Q *ostart, Q *olen)
{
    struct bosfs_group g;
    D k, n;
    if (!want || !v->sb.free_blocks) return BOSFS_ENOSPC;
    if (v->hint >= v->sb.ngroups) v->hint = 0;
    for (k = 0, n = v->hint; k < v->sb.ngroups; k++, n = n + 1 == v->sb.ngroups ? 0 : n + 1) {
        D i, bs = 0, bl = 0;
        TRY(grp_rd(v, n, &g));
        if (!g.free_blocks) continue;
        TRY(map_rd(v, n, &g, 2));
        for (i = gfirst(n); i < g.nblocks; ) {
            D s;
            if (!(i & 7) && v->bb[i >> 3] == 0xFF) { i += 8; continue; }
            if (bit(v->bb, i)) { i++; continue; }
            for (s = i; i < g.nblocks && i - s < want && !bit(v->bb, i); )
                i += !(i & 7) && !v->bb[i >> 3] && i + 8 <= g.nblocks && i - s + 8 <= want ? 8 : 1;
            if (i - s > bl) { bs = s; bl = i - s; }
            if (bl >= want) break;
        }
        if (!bl) return BOSFS_ECORR;                    /* la cabecera dice que hay y el mapa que no */
        *ostart = gstart(n) + bs;
        *olen = bl;
        v->hint = n;
        return marcar(v, *ostart, bl, 1);
    }
    return BOSFS_ENOSPC;
}

static int alloc_ino(struct bosfs *v, D cerca, D *out)
{
    struct bosfs_group g;
    D k, n = cerca / GI, i;
    if (!v->sb.free_inodes) return BOSFS_ENOSPC;
    for (k = 0; k < v->sb.ngroups; k++, n = n + 1 >= v->sb.ngroups ? 0 : n + 1) {
        TRY(grp_rd(v, n, &g));
        if (!g.free_inodes) continue;
        TRY(map_rd(v, n, &g, 3));
        for (i = 0; i < GI && bit(v->bb, i); i++) ;
        if (i == GI) return BOSFS_ECORR;
        v->bb[i >> 3] |= (B)(1u << (i & 7));
        TRY(meta_wr(v, gstart(n) + 3, v->bb));
        g.free_inodes--;
        v->sb.free_inodes--;
        *out = n * GI + i;
        return grp_wr(v, n, &g);
    }
    return BOSFS_ENOSPC;
}
static int free_ino(struct bosfs *v, D ino)
{
    struct bosfs_group g;
    D n = ino / GI, i = ino % GI;
    TRY(grp_rd(v, n, &g));
    TRY(map_rd(v, n, &g, 3));
    if (!bit(v->bb, i)) return BOSFS_ECORR;
    v->bb[i >> 3] ^= (B)(1u << (i & 7));
    TRY(meta_wr(v, gstart(n) + 3, v->bb));
    g.free_inodes++;
    v->sb.free_inodes++;
    return grp_wr(v, n, &g);
}
#endif
/* ---- inodos y tramos ---- */
static Q ino_blk(D ino) { return gstart(ino / GI) + 4 + ino % GI / IPB; }
static int ino_rd(struct bosfs *v, D ino, struct bosfs_inode *in)
{
    if (!ino || ino / GI >= v->sb.ngroups) return BOSFS_ECORR;
    TRY(meta_rd(v, ino_blk(ino), v->ib));
    memcpy(in, v->ib + ino % IPB * 512, 512);
    return in->sum != ino_sum(in) || (in->type != BOSFS_T_FILE && in->type != BOSFS_T_DIR) ? BOSFS_ECORR : 0;
}
#ifndef BOSFS_RO
static int ino_wr(struct bosfs *v, D ino, struct bosfs_inode *in)
{
    in->sum = ino_sum(in);
    TRY(meta_rd(v, ino_blk(ino), v->ib));
    memcpy(v->ib + ino % IPB * 512, in, 512);
    return meta_wr(v, ino_blk(ino), v->ib);
}
#endif
/* deja en v->xb el bloque de tramos numero idx de la cadena que empieza en head */
static D xb_sum(struct bosfs *v)
{
    D s = crc(0, v->xb, 12);
    return crc(s, v->xb + 16, BS - 16);
}
static int xb_carga(struct bosfs *v, Q head, D idx)
{
    struct bosfs_xhead *h = (struct bosfs_xhead *)v->xb;
    if (!v->xbno || v->xhead != head || v->xidx > idx) { v->xbno = 0; v->xhead = head; }
    while (!v->xbno || v->xidx < idx) {
        Q b = v->xbno ? h->nextblk : head;
        D i = v->xbno ? v->xidx + 1 : 0;
        v->xbno = 0;
        if (!b || b >= v->sb.nblocks) return BOSFS_ECORR;
        TRY(meta_rd(v, b, v->xb));
        if (h->sum != xb_sum(v) || h->n > BOSFS_XEXT) return BOSFS_ECORR;
        v->xbno = b;
        v->xidx = i;
    }
    return 0;
}
#ifndef BOSFS_RO
static int xb_guarda(struct bosfs *v)
{
    ((struct bosfs_xhead *)v->xb)->sum = xb_sum(v);
    return meta_wr(v, v->xbno, v->xb);
}
#endif
static int ext_get(struct bosfs *v, const struct bosfs_inode *in, D i, struct bosfs_ext *e)
{
    if (i < BOSFS_NEXT) *e = in->ext[i];
    else {
        i -= BOSFS_NEXT;
        TRY(xb_carga(v, in->xblock, i / BOSFS_XEXT));
        memcpy(e, v->xb + 16 + i % BOSFS_XEXT * 16, 16);
    }
    return !e->len || e->start % GB < META || e->start + e->len > v->sb.nblocks || e->start % GB + e->len > GB
           ? BOSFS_ECORR : 0;
}
#ifndef BOSFS_RO
static int ext_put(struct bosfs *v, struct bosfs_inode *in, D i, const struct bosfs_ext *e)
{
    if (i < BOSFS_NEXT) { in->ext[i] = *e; return 0; }
    i -= BOSFS_NEXT;
    TRY(xb_carga(v, in->xblock, i / BOSFS_XEXT));
    memcpy(v->xb + 16 + i % BOSFS_XEXT * 16, e, 16);
    if (((struct bosfs_xhead *)v->xb)->n <= i % BOSFS_XEXT) ((struct bosfs_xhead *)v->xb)->n = i % BOSFS_XEXT + 1;
    return xb_guarda(v);
}
/* agrega un tramo al final (lo junta con el ultimo si siguen) */
static int add_extent(struct bosfs *v, struct bosfs_inode *in, Q start, Q len)
{
    struct bosfs_ext e;
    D i = in->next;
    if (i) {
        TRY(ext_get(v, in, i - 1, &e));
        if (e.start + e.len == start && e.start / GB == start / GB) {
            e.len += (D)len;
            return ext_put(v, in, i - 1, &e);
        }
    }
    if (i >= BOSFS_NEXT && (i - BOSFS_NEXT) % BOSFS_XEXT == 0) {    /* hace falta otro bloque de tramos */
        Q b, l;
        D idx = (i - BOSFS_NEXT) / BOSFS_XEXT;
        TRY(alloc_run(v, 1, &b, &l));
        if (idx) {
            TRY(xb_carga(v, in->xblock, idx - 1));
            ((struct bosfs_xhead *)v->xb)->nextblk = b;
            TRY(xb_guarda(v));
        } else in->xblock = b;
        memset(v->xb, 0, BS);
        v->xbno = b; v->xhead = in->xblock; v->xidx = idx;
        TRY(xb_guarda(v));
    }
    e.start = start; e.len = (D)len; e.pad = 0;
    TRY(ext_put(v, in, i, &e));
    in->next++;
    return 0;
}
#endif
static Q file_block(struct bosfs *v, const struct bosfs_inode *in, Q fb)
{
    struct bosfs_ext e;
    D i;
    for (i = 0; i < in->next; i++) {
        if (ext_get(v, in, i, &e)) return 0;
        if (fb < e.len) return e.start + fb;
        fb -= e.len;
    }
    return 0;
}
#ifndef BOSFS_RO
static int free_extents(struct bosfs *v, struct bosfs_inode *in)
{
    struct bosfs_ext e;
    D i, nx = in->next > BOSFS_NEXT ? (in->next - BOSFS_NEXT + BOSFS_XEXT - 1) / BOSFS_XEXT : 0;
    for (i = 0; i < in->next; i++) {
        TRY(ext_get(v, in, i, &e));
        TRY(marcar(v, e.start, e.len, 0));
    }
    for (i = nx; i--; ) {                               /* los de la cadena, del ultimo al primero */
        TRY(xb_carga(v, in->xblock, i));
        TRY(marcar(v, v->xbno, 1, 0));
    }
    in->next = 0;
    in->xblock = 0;
    v->xbno = 0;
    return 0;
}
#endif
long long bosfs_read(struct bosfs *v, const struct bosfs_inode *in, Q off, void *buf, Q n)
{
    B *out = buf;
    Q done = 0, fpos = 0;
    struct bosfs_ext e;
    D i;
    if (off >= in->size) return 0;
    if (n > in->size - off) n = in->size - off;
    for (i = 0; i < in->next && done < n; i++) {
        Q eb, skip;
        TRY(ext_get(v, in, i, &e));
        eb = (Q)e.len * BS;
        if (off + done >= fpos + eb) { fpos += eb; continue; }
        skip = off + done - fpos;
        while (done < n && skip < eb) {
            Q blk = e.start + skip / BS, inb = skip % BS, c = n - done;
            if (!inb && c >= BS) {                      /* bloques enteros: directo, de una vez */
                Q nb = c / BS, left = e.len - skip / BS;
                if (nb > left) nb = left;
                if (nb > 256) nb = 256;
                if (v->rd(v->ctx, blk * BOSFS_SPB, (D)(nb * BOSFS_SPB), out + done)) return BOSFS_EIO;
                c = nb * BS;
            } else {
                if (c > BS - inb) c = BS - inb;
                TRY(blk_rd(v, blk, v->b1));
                memcpy(out + done, v->b1 + inb, c);
            }
            done += c;
            skip += c;
        }
        fpos += eb;
    }
    return done == n ? (long long)done : BOSFS_ECORR;
}

/* ---- carpetas ---- */
static int may(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int name_eq(const B *a, int na, const char *b, int nb)
{
    int i;
    if (na != nb) return 0;
    for (i = 0; i < na; i++) if (may(a[i]) != may((B)b[i])) return 0;
    return 1;
}
static D rec_need(int nlen) { return (D)((8 + nlen + 7) & ~7); }
static struct bosfs_dirent *ent_at(struct bosfs *v, D off)      /* 0 = entrada rota */
{
    struct bosfs_dirent *e = (struct bosfs_dirent *)(v->db + off);
    return e->rec < 8 || (e->rec & 7) || off + e->rec > BS || (e->ino && rec_need(e->nlen) > e->rec) ? 0 : e;
}
#ifndef BOSFS_RO
static void put_ent(B *p, D ino, W rec, const char *name, int nlen, int type)
{
    struct bosfs_dirent *e = (struct bosfs_dirent *)p;
    e->ino = ino; e->rec = rec; e->nlen = (B)nlen; e->type = (B)type;
    memcpy(p + 8, name, (Q)nlen);
}
#endif
static int dir_blk(struct bosfs *v, const struct bosfs_inode *d, Q fb, Q *b)    /* bloque fb de la carpeta a v->db */
{
    *b = file_block(v, d, fb);
    return *b ? meta_rd(v, *b, v->db) : BOSFS_ECORR;
}

int bosfs_list(struct bosfs *v, D dino, bosfs_dir_cb cb, void *ctx)
{
    struct bosfs_inode d, f;
    Q fb, b;
    char nm[BOSFS_NAMEMAX + 1];
    TRY(ino_rd(v, dino, &d));
    if (d.type != BOSFS_T_DIR) return BOSFS_ENOTDIR;
    for (fb = 0; fb < d.size / BS; fb++) {
        D off, rec;
        TRY(dir_blk(v, &d, fb, &b));
        for (off = 0; off < BS; off += rec) {
            struct bosfs_dirent *e = ent_at(v, off);
            D ino;
            int nl, ty;
            if (!e) return BOSFS_ECORR;
            rec = e->rec;
            if (!(ino = e->ino)) continue;
            nl = e->nlen; ty = e->type;
            memcpy(nm, v->db + off + 8, (Q)nl);
            nm[nl] = 0;
            if (cb(ctx, nm, nl, ino, ty, ty == BOSFS_T_FILE && !ino_rd(v, ino, &f) ? f.size : 0)) return 0;
            TRY(meta_rd(v, b, v->db));                  /* el aviso pudo usar los buffers */
        }
    }
    return 0;
}

static int dir_find(struct bosfs *v, D dino, const char *name, int nlen, D *ino, int *type)
{
    struct bosfs_inode d;
    Q fb, b;
    TRY(ino_rd(v, dino, &d));
    if (d.type != BOSFS_T_DIR) return BOSFS_ENOTDIR;
    *type = BOSFS_T_DIR;
    if (nlen == 1 && name[0] == '.') { *ino = dino; return 0; }
    if (nlen == 2 && name[0] == '.' && name[1] == '.') { *ino = d.parent; return 0; }
    for (fb = 0; fb < d.size / BS; fb++) {
        D off;
        struct bosfs_dirent *e;
        TRY(dir_blk(v, &d, fb, &b));
        for (off = 0; off < BS; off += e->rec) {
            if (!(e = ent_at(v, off))) return BOSFS_ECORR;
            if (e->ino && name_eq(v->db + off + 8, e->nlen, name, nlen)) { *ino = e->ino; *type = e->type; return 0; }
        }
    }
    return BOSFS_ENOENT;
}
#ifndef BOSFS_RO
static int dir_add(struct bosfs *v, D dino, const char *name, int nlen, D ino, int type)
{
    struct bosfs_inode d;
    Q fb, b, l;
    D need = rec_need(nlen);
    TRY(ino_rd(v, dino, &d));
    d.mtime = v->now;
    for (fb = 0; fb < d.size / BS; fb++) {
        D off;
        struct bosfs_dirent *e;
        TRY(dir_blk(v, &d, fb, &b));
        for (off = 0; off < BS; off += e->rec) {
            D used;
            if (!(e = ent_at(v, off))) return BOSFS_ECORR;
            used = e->ino ? rec_need(e->nlen) : 0;
            if (e->rec - used < need) continue;
            if (used) {                                 /* partir: la vieja se queda con lo suyo */
                W rest = (W)(e->rec - used);
                e->rec = (W)used;
                put_ent(v->db + off + used, ino, rest, name, nlen, type);
            } else put_ent(v->db + off, ino, e->rec, name, nlen, type);
            TRY(meta_wr(v, b, v->db));
            return ino_wr(v, dino, &d);
        }
    }
    TRY(alloc_run(v, 1, &b, &l));                       /* sin lugar: un bloque mas */
    memset(v->db, 0, BS);
    put_ent(v->db, ino, (W)BS, name, nlen, type);
    TRY(meta_wr(v, b, v->db));
    TRY(add_extent(v, &d, b, 1));
    d.size += BS;
    return ino_wr(v, dino, &d);
}
static int dir_del(struct bosfs *v, D dino, const char *name, int nlen)
{
    struct bosfs_inode d;
    Q fb, b;
    TRY(ino_rd(v, dino, &d));
    for (fb = 0; fb < d.size / BS; fb++) {
        D off;
        struct bosfs_dirent *e, *prev = 0;
        TRY(dir_blk(v, &d, fb, &b));
        for (off = 0; off < BS; off += e->rec, prev = e) {
            if (!(e = ent_at(v, off))) return BOSFS_ECORR;
            if (!e->ino || !name_eq(v->db + off + 8, e->nlen, name, nlen)) continue;
            if (prev) prev->rec = (W)(prev->rec + e->rec);      /* el hueco se lo queda la de antes */
            else { e->ino = 0; e->nlen = 0; }
            TRY(meta_wr(v, b, v->db));
            d.mtime = v->now;
            return ino_wr(v, dino, &d);
        }
    }
    return BOSFS_ENOENT;
}
static int dir_vacia(struct bosfs *v, D dino)
{
    struct bosfs_inode d;
    Q fb, b;
    TRY(ino_rd(v, dino, &d));
    for (fb = 0; fb < d.size / BS; fb++) {
        D off;
        struct bosfs_dirent *e;
        TRY(dir_blk(v, &d, fb, &b));
        for (off = 0; off < BS; off += e->rec) {
            if (!(e = ent_at(v, off))) return BOSFS_ECORR;
            if (e->ino) return BOSFS_ENOTEMPTY;
        }
    }
    return 0;
}
#endif
/* ---- rutas ---- */
static int sep(int c) { return c == '/' || c == '\\'; }
static int walk(struct bosfs *v, const char *p, D *parent, const char **last, int *lastlen)
{
    D cur = BOSFS_ROOT;
    for (;;) {
        int n = 0, q, type;
        while (sep(*p)) p++;
        while (p[n] && !sep(p[n])) n++;
        for (q = n; sep(p[q]); q++) ;
        if (!n || !p[q]) { *parent = cur; *last = p; *lastlen = n; return 0; }
        TRY(dir_find(v, cur, p, n, &cur, &type));
        if (type != BOSFS_T_DIR) return BOSFS_ENOTDIR;
        p += n;
    }
}
int bosfs_lookup(struct bosfs *v, const char *path, D *ino, struct bosfs_inode *in)
{
    D i;
    const char *last;
    int n, type;
    TRY(walk(v, path, &i, &last, &n));
    if (n) TRY(dir_find(v, i, last, n, &i, &type));
    if (ino) *ino = i;
    return in ? ino_rd(v, i, in) : 0;
}
bos_u64 bosfs_data_blocks(const struct bosfs *v) { return v->sb.nblocks - (Q)v->sb.ngroups * META - BOSFS_JBLOCKS; }

#ifndef BOSFS_RO
static int valid_name(const char *s, int n)
{
    int i;
    if (n <= 0 || n > (int)BOSFS_NAMEMAX || (s[0] == '.' && (n == 1 || (n == 2 && s[1] == '.')))) return 0;
    for (i = 0; i < n; i++) if ((B)s[i] < 32 || s[i] == ':' || sep(s[i])) return 0;
    return 1;
}

/* ---- escribir ---- */
/* bloques nuevos con los datos dentro (todavia nadie los ve) */
static int meter_datos(struct bosfs *v, struct bosfs_inode *in, const B *src, Q size)
{
    Q need = (size + BS - 1) / BS, got = 0, pos = 0;
    while (got < need) {
        Q s, l, k = 0;
        TRY(alloc_run(v, need - got, &s, &l));
        while (k < l) {
            Q nb = (size - pos) / BS;
            if (nb > l - k) nb = l - k;
            if (nb > 256) nb = 256;
            if (nb) {
                if (v->wr(v->ctx, (s + k) * BOSFS_SPB, (D)(nb * BOSFS_SPB), src + pos)) return BOSFS_EIO;
                pos += nb * BS;
                k += nb;
            } else {                                    /* el ultimo, a medias: completar con ceros */
                memset(v->b1, 0, BS);
                memcpy(v->b1, src + pos, size - pos);
                TRY(blk_wr(v, s + k, v->b1));
                pos = size;
                k++;
            }
        }
        v->txdata = 1;
        TRY(add_extent(v, in, s, l));
        got += l;
    }
    in->size = size;
    return 0;
}
static int escribir(struct bosfs *v, const char *path, const void *data, Q size)
{
    struct bosfs_inode in, old;
    D parent, ino = 0;
    const char *name;
    int nlen, type, r;
    TRY(walk(v, path, &parent, &name, &nlen));
    if (!valid_name(name, nlen)) return BOSFS_ENAME;
    r = dir_find(v, parent, name, nlen, &ino, &type);
    if (r && r != BOSFS_ENOENT) return r;
    if (!r && type == BOSFS_T_DIR) return BOSFS_EISDIR;
    if ((size + BS - 1) / BS > v->sb.free_blocks) return BOSFS_ENOSPC;
    v->hint = (ino ? ino : parent) / GI;
    memset(&in, 0, sizeof in);
    in.type = BOSFS_T_FILE;
    in.mode = 0644;
    in.nlink = 1;
    in.parent = parent;
    in.mtime = in.ctime = v->now;
    TRY(meter_datos(v, &in, data, size));
    if (!r) {                                           /* reemplazar: lo que no son datos se queda */
        TRY(ino_rd(v, ino, &old));
        in.mode = old.mode; in.uid = old.uid; in.gid = old.gid;
        in.ctime = old.ctime;
        in.ablock = old.ablock;
        memcpy(in.attrs, old.attrs, sizeof in.attrs);
        v->xbno = 0;
        TRY(free_extents(v, &old));
    } else {
        TRY(alloc_ino(v, parent, &ino));
        TRY(dir_add(v, parent, name, nlen, ino, BOSFS_T_FILE));
    }
    return ino_wr(v, ino, &in);
}
int bosfs_write(struct bosfs *v, const char *path, const void *data, Q size)
{
    TRY(empezar(v));
    return acabar(v, escribir(v, path, data, size));
}

static int hacer_dir(struct bosfs *v, const char *path)
{
    struct bosfs_inode in;
    D parent, ino;
    const char *name;
    int nlen, type, r;
    Q b, l;
    TRY(walk(v, path, &parent, &name, &nlen));
    if (!nlen) return BOSFS_EEXIST;
    if (!valid_name(name, nlen)) return BOSFS_ENAME;
    r = dir_find(v, parent, name, nlen, &ino, &type);
    if (r != BOSFS_ENOENT) return r ? r : BOSFS_EEXIST;
    TRY(alloc_ino(v, parent, &ino));
    v->hint = ino / GI;
    TRY(alloc_run(v, 1, &b, &l));
    memset(v->db, 0, BS);
    put_ent(v->db, 0, (W)BS, "", 0, 0);
    TRY(meta_wr(v, b, v->db));
    memset(&in, 0, sizeof in);
    in.type = BOSFS_T_DIR;
    in.mode = 0755;
    in.nlink = 1;
    in.parent = parent;
    in.size = BS;
    in.mtime = in.ctime = v->now;
    in.next = 1;
    in.ext[0].start = b;
    in.ext[0].len = 1;
    TRY(ino_wr(v, ino, &in));
    return dir_add(v, parent, name, nlen, ino, BOSFS_T_DIR);
}
int bosfs_mkdir(struct bosfs *v, const char *path)
{
    TRY(empezar(v));
    return acabar(v, hacer_dir(v, path));
}

static int soltar_ino(struct bosfs *v, D ino)
{
    struct bosfs_inode in;
    TRY(ino_rd(v, ino, &in));
    v->xbno = 0;
    TRY(free_extents(v, &in));
    if (in.ablock) TRY(marcar(v, in.ablock, 1, 0));
    return free_ino(v, ino);
}
static int borrar(struct bosfs *v, const char *path)
{
    D parent, ino;
    const char *name;
    int nlen, type;
    TRY(walk(v, path, &parent, &name, &nlen));
    if (!nlen) return BOSFS_EBUSY;
    if (!valid_name(name, nlen)) return BOSFS_ENAME;
    TRY(dir_find(v, parent, name, nlen, &ino, &type));
    if (type == BOSFS_T_DIR) TRY(dir_vacia(v, ino));
    TRY(dir_del(v, parent, name, nlen));
    return soltar_ino(v, ino);
}
int bosfs_remove(struct bosfs *v, const char *path)
{
    TRY(empezar(v));
    return acabar(v, borrar(v, path));
}

static int mover(struct bosfs *v, const char *from, const char *to)
{
    struct bosfs_inode in;
    D p1, p2, ino, tino, a;
    const char *n1, *n2;
    int l1, l2, t1, t2, r;
    TRY(walk(v, from, &p1, &n1, &l1));
    if (!l1 || !valid_name(n1, l1)) return BOSFS_EBUSY;
    TRY(dir_find(v, p1, n1, l1, &ino, &t1));
    TRY(walk(v, to, &p2, &n2, &l2));
    if (!l2) { n2 = n1; l2 = l1; }                      /* "/": a la raiz con el mismo nombre */
    else if (!dir_find(v, p2, n2, l2, &tino, &t2) && t2 == BOSFS_T_DIR && tino != ino) {
        p2 = tino; n2 = n1; l2 = l1;                    /* a una carpeta que ya existe: adentro */
    }
    if (!valid_name(n2, l2)) return BOSFS_ENAME;
    if (t1 == BOSFS_T_DIR)                              /* una carpeta no puede ir dentro de si misma */
        for (a = p2; ; a = in.parent) {
            if (a == ino) return BOSFS_EBUSY;
            if (a == BOSFS_ROOT) break;
            TRY(ino_rd(v, a, &in));
        }
    r = dir_find(v, p2, n2, l2, &tino, &t2);
    if (r && r != BOSFS_ENOENT) return r;
    if (!r && tino != ino) {
        if (t2 == BOSFS_T_DIR || t1 == BOSFS_T_DIR) return BOSFS_EEXIST;
        TRY(dir_del(v, p2, n2, l2));                    /* reemplazar un archivo */
        TRY(soltar_ino(v, tino));
    }
    TRY(dir_del(v, p1, n1, l1));
    TRY(dir_add(v, p2, n2, l2, ino, t1));
    TRY(ino_rd(v, ino, &in));
    in.parent = p2;
    return ino_wr(v, ino, &in);
}
int bosfs_rename(struct bosfs *v, const char *from, const char *to)
{
    TRY(empezar(v));
    return acabar(v, mover(v, from, to));
}

/* ---- atributos: uno tras otro en v->ab (v->alen bytes). En el disco van en el inodo si caben en 256 bytes; si no, todos
 * en un bloque aparte ---- */
static D a_tam(const struct bosfs_attr *a) { return (4u + a->nlen + a->vlen + 3) & ~3u; }
static struct bosfs_attr *a_en(struct bosfs *v, D off)          /* 0 = se acabaron o esta roto */
{
    struct bosfs_attr *a = (struct bosfs_attr *)(v->ab + off);
    return off + 4 > v->alen || !a->type || off + a_tam(a) > v->alen ? 0 : a;
}
static int a_carga(struct bosfs *v, const struct bosfs_inode *in)
{
    D off = 0;
    if (in->ablock) {
        struct bosfs_ahead h;
        TRY(meta_rd(v, in->ablock, v->ab));
        memcpy(&h, v->ab, 8);
        if (h.len > BOSFS_AMAX || h.sum != crc(0, v->ab + 8, h.len)) return BOSFS_ECORR;
        memmove(v->ab, v->ab + 8, h.len);
        v->alen = h.len;
        return 0;
    }
    memcpy(v->ab, in->attrs, 256);
    v->alen = 256;
    while (a_en(v, off)) off += a_tam(a_en(v, off));
    v->alen = off;
    return 0;
}
static int a_guarda(struct bosfs *v, struct bosfs_inode *in)
{
    memset(in->attrs, 0, sizeof in->attrs);
    if (v->alen <= 256) {
        memcpy(in->attrs, v->ab, v->alen);
        if (in->ablock) TRY(marcar(v, in->ablock, 1, 0));
        in->ablock = 0;
        return 0;
    }
    if (!in->ablock) { Q l; TRY(alloc_run(v, 1, &in->ablock, &l)); }
    {
        struct bosfs_ahead h;
        h.len = v->alen;
        h.sum = crc(0, v->ab, v->alen);
        memset(v->b1, 0, BS);
        memcpy(v->b1, &h, 8);
        memcpy(v->b1 + 8, v->ab, v->alen);
    }
    return meta_wr(v, in->ablock, v->b1);
}
static int a_busca(struct bosfs *v, const char *name, int nlen, D *off)
{
    struct bosfs_attr *a;
    for (*off = 0; (a = a_en(v, *off)); *off += a_tam(a))
        if (name_eq((B *)a + 4, a->nlen, name, nlen)) return 0;
    return BOSFS_ENOATTR;
}
static int a_nombre(const char *s)                              /* largo del nombre, o 0 si no vale */
{
    int n;
    for (n = 0; s[n]; n++) if ((B)s[n] < 33 || s[n] == '=' || n >= (int)BOSFS_ANAME) return 0;
    return n;
}
int bosfs_attr_get(struct bosfs *v, const char *path, const char *name, int *type, void *val, int max)
{
    struct bosfs_inode in;
    struct bosfs_attr *a;
    D off;
    int n = a_nombre(name);
    if (!n) return BOSFS_ENAME;
    TRY(bosfs_lookup(v, path, 0, &in));
    TRY(a_carga(v, &in));
    TRY(a_busca(v, name, n, &off));
    a = a_en(v, off);
    if (type) *type = a->type;
    if (max > 0) memcpy(val, (B *)a + 4 + a->nlen, (Q)(a->vlen < max ? a->vlen : max));
    return a->vlen;
}
int bosfs_attr_list(struct bosfs *v, const char *path, bosfs_attr_cb cb, void *ctx)
{
    struct bosfs_inode in;
    struct bosfs_attr *a;
    D off;
    TRY(bosfs_lookup(v, path, 0, &in));
    TRY(a_carga(v, &in));
    for (off = 0; (a = a_en(v, off)); off += a_tam(a))
        if (cb(ctx, (char *)a + 4, a->nlen, a->type, (B *)a + 4 + a->nlen, a->vlen)) break;
    return 0;
}
static int a_poner(struct bosfs *v, const char *path, const char *name, int type, const void *val, int vlen)
{
    struct bosfs_inode in;
    struct bosfs_attr *a;
    D ino, off;
    int n = a_nombre(name), r;
    if (!n) return BOSFS_ENAME;
    if (vlen > (int)BOSFS_AMAX) return BOSFS_ENOSPC;
    TRY(bosfs_lookup(v, path, &ino, &in));
    TRY(a_carga(v, &in));
    r = a_busca(v, name, n, &off);
    if (r && vlen < 0) return r;
    if (!r) {                                           /* quitar el que habia */
        D t = a_tam(a_en(v, off));
        memmove(v->ab + off, v->ab + off + t, v->alen - off - t);
        v->alen -= t;
    }
    if (vlen >= 0) {
        struct bosfs_attr h;
        D t;
        h.type = (B)type; h.nlen = (B)n; h.vlen = (W)vlen;
        t = a_tam(&h);
        if (v->alen + t > BOSFS_AMAX) return BOSFS_ENOSPC;
        a = (struct bosfs_attr *)(v->ab + v->alen);
        memset(a, 0, t);
        *a = h;
        memcpy((B *)a + 4, name, (Q)n);
        memcpy((B *)a + 4 + n, val, (Q)vlen);
        v->alen += t;
    }
    v->hint = ino / GI;
    TRY(a_guarda(v, &in));
    return ino_wr(v, ino, &in);
}
int bosfs_attr_set(struct bosfs *v, const char *path, const char *name, int type, const void *val, int vlen)
{
    TRY(empezar(v));
    return acabar(v, a_poner(v, path, name, type, val, vlen));
}

static int glob(const char *p, const B *s, int n)               /* * = cualquier cosa; sin distinguir mayusculas */
{
    const char *star = 0;
    int i = 0, m = 0;
    while (i < n) {
        if (*p == '*') { star = p++; m = i; }
        else if (*p && may((B)*p) == may(s[i])) { p++; i++; }
        else if (star) { p = star + 1; i = ++m; }
        else return 0;
    }
    while (*p == '*') p++;
    return !*p;
}
int bosfs_find(struct bosfs *v, const char *query, bosfs_find_cb cb, void *ctx)
{
    struct { D ino, fb, off; int plen; } pila[32];              /* sin recursion: la pila del kernel es chica */
    struct bosfs_inode d;
    char path[1024], name[BOSFS_ANAME + 1];
    int sp = 0, n = 0;
    const char *val = 0;
    while (query[n] && query[n] != '=' && n < (int)BOSFS_ANAME) { name[n] = query[n]; n++; }
    name[n] = 0;
    if (query[n] == '=') val = query + n + 1;
    if ((query[n] && !val) || !a_nombre(name)) return BOSFS_ENAME;
    pila[0].ino = BOSFS_ROOT; pila[0].fb = pila[0].off = 0; pila[0].plen = 0;
    while (sp >= 0) {
        struct bosfs_dirent *e;
        Q b;
        D ino;
        int pl = pila[sp].plen, nl, ty;
        TRY(ino_rd(v, pila[sp].ino, &d));
        if (pila[sp].fb >= d.size / BS) { sp--; continue; }
        TRY(dir_blk(v, &d, pila[sp].fb, &b));
        ino = 0;
        while (pila[sp].off < BS && !ino) {
            if (!(e = ent_at(v, pila[sp].off))) return BOSFS_ECORR;
            ino = e->ino; nl = e->nlen; ty = e->type;
            if (ino && pl + nl + 2 < (int)sizeof path) {
                path[pl] = '/';
                memcpy(path + pl + 1, v->db + pila[sp].off + 8, (Q)nl);
                path[pl + 1 + nl] = 0;
            } else ino = 0;
            pila[sp].off += e->rec;
        }
        if (!ino) { pila[sp].fb++; pila[sp].off = 0; continue; }
        TRY(ino_rd(v, ino, &d));
        if (d.ablock || d.attrs[0]) {
            D off;
            TRY(a_carga(v, &d));
            if (!a_busca(v, name, n, &off)) {
                struct bosfs_attr *a = a_en(v, off);
                if ((!val || (a->type == BOSFS_A_TEXT && glob(val, (B *)a + 4 + a->nlen, a->vlen))) && cb(ctx, path)) return 0;
            }
        }
        if (ty == BOSFS_T_DIR && sp < 31) {
            sp++;
            pila[sp].ino = ino; pila[sp].fb = pila[sp].off = 0; pila[sp].plen = pl + 1 + nl;
        }
    }
    return 0;
}

/* ---- crear, montar y crecer ---- */
static Q aprovechable(Q nb)                             /* bloques que se pueden usar de nb: un ultimo grupo muy chico no */
{
    Q r = nb % GB;
    if (nb >= 0x7FFFFull * GB) return 0x7FFFFull * GB;  /* los numeros de inodo son de 32 bits: hasta 64 TB */
    return r && r < BOSFS_GMIN ? nb - r : nb;
}
/* escribe un grupo vacio (usa la memoria de la operacion: no puede haber una a medias) */
static int grupo_nuevo(struct bosfs *v, const struct bosfs_super *sb, D n, D *libres)
{
    struct bosfs_group g;
    D sz = n + 1 == sb->ngroups ? (D)(sb->nblocks - gstart(n)) : GB, i, usados = gfirst(n) + (n == 0);
    B *m = v->tx;
    memset(m, 0, 4 * BS);
    if (n) memcpy(m, sb, sizeof *sb);
    for (i = 0; i < GB; i++) if (i < usados || i >= sz) m[2 * BS + (i >> 3)] |= (B)(1u << (i & 7));
    for (i = 0; i < BS * 8; i++) if (i >= GI || (!n && i < 2)) m[3 * BS + (i >> 3)] |= (B)(1u << (i & 7));
    memset(&g, 0, sizeof g);
    memcpy(g.magic, "BGRP", 4);
    g.index = n;
    g.nblocks = sz;
    g.free_blocks = sz - usados;
    g.free_inodes = n ? GI : GI - 2;
    g.bmap_sum = crc(0, m + 2 * BS, BS);
    g.imap_sum = crc(0, m + 3 * BS, BS);
    g.sum = gr_sum(&g);
    memcpy(m + BS, &g, sizeof g);
    *libres = g.free_blocks;
    return v->wr(v->ctx, gstart(n) * BOSFS_SPB, 4 * BOSFS_SPB, m) ? BOSFS_EIO : 0;
}

int bosfs_mkfs(struct bosfs *v, Q nsectors, const char *label)
{
    struct bosfs_super *sb = &v->sb;
    struct bosfs_inode root;
    Q nb = aprovechable(nsectors / BOSFS_SPB);
    D n, k, libres;
    if (!v->tx || nb < BOSFS_GMIN) return BOSFS_EFMT;
    olvidar(v);
    v->ro = 5;                                          /* hasta montarlo */
    memset(sb, 0, sizeof *sb);
    memcpy(sb->magic, "BOSFS-02", 8);
    sb->version = 2;
    sb->bsize = BS;
    sb->nblocks = nb;
    sb->group_blocks = GB;
    sb->ngroups = (D)((nb + GB - 1) / GB);
    sb->inodes_group = GI;
    sb->isize = 512;
    sb->jstart = META;
    sb->jblocks = BOSFS_JBLOCKS;
    sb->mtime = v->now;
    sb->state = 1;
    memcpy(sb->uuid, v->seed, 16);
    for (k = 0; label && label[k] && k < 31; k++) sb->label[k] = label[k];
    sb->free_blocks = nb - (Q)sb->ngroups * META - BOSFS_JBLOCKS - 1;       /* - la carpeta raiz */
    sb->free_inodes = (Q)sb->ngroups * GI - 2;
    sb->sum = sb_sum(sb);
    memset(v->b1, 0, BS);                               /* primero, que lo de antes ya no se pueda montar */
    if (blk_wr(v, 0, v->b1) || flush(v)) return BOSFS_EIO;
    for (n = 0; n < sb->ngroups; n++) TRY(grupo_nuevo(v, sb, n, &libres));
    memset(v->b1, 0, BS);
    TRY(blk_wr(v, sb->jstart, v->b1));                  /* diario vacio */
    memset(&root, 0, sizeof root);
    root.type = BOSFS_T_DIR;
    root.mode = 0755;
    root.nlink = 1;
    root.parent = BOSFS_ROOT;
    root.size = BS;
    root.mtime = root.ctime = v->now;
    root.next = 1;
    root.ext[0].start = gfirst(0);
    root.ext[0].len = 1;
    root.sum = ino_sum(&root);
    memcpy(v->b1 + 512, &root, 512);
    TRY(blk_wr(v, ino_blk(BOSFS_ROOT), v->b1));
    memset(v->b1, 0, BS);
    put_ent(v->b1, 0, (W)BS, "", 0, 0);
    TRY(blk_wr(v, gfirst(0), v->b1));
    TRY(flush(v));
    memset(v->b1, 0, BS);                               /* y al final, el superbloque */
    memcpy(v->b1, sb, sizeof *sb);
    if (blk_wr(v, 0, v->b1) || flush(v)) return BOSFS_EIO;
    v->hint = 0;
    return 0;
}
#endif

static int sb_ok(const struct bosfs_super *s)
{
    return !memcmp(s->magic, "BOSFS-02", 8) && s->sum == sb_sum(s) && s->bsize == BS && s->group_blocks == GB &&
           s->inodes_group == GI && s->isize == 512 && s->jstart == META && s->jblocks == BOSFS_JBLOCKS &&
           s->ngroups == (s->nblocks + GB - 1) / GB && s->nblocks >= BOSFS_GMIN;
}

#ifndef BOSFS_RO
static int crecer(struct bosfs *v, Q nb)
{
    struct bosfs_super s = v->sb;
    struct bosfs_group g;
    D u = v->sb.ngroups - 1, n, libres, sz;
    s.nblocks = nb;
    s.ngroups = (D)((nb + GB - 1) / GB);
    s.sum = sb_sum(&s);
    olvidar(v);
    /* 1. los grupos nuevos: todavia nadie los apunta, un apagon aqui no cambia nada */
    for (n = v->sb.ngroups; n < s.ngroups; n++) {
        TRY(grupo_nuevo(v, &s, n, &libres));
        s.free_blocks += libres;
        s.free_inodes += GI;
    }
    TRY(flush(v));
    /* 2. en una sola operacion: el que estaba a medias se completa y el superbloque dice el tamano nuevo */
    TRY(grp_rd(v, u, &g));
    sz = nb - gstart(u) > GB ? GB : (D)(nb - gstart(u));
    if (sz > g.nblocks) {
        TRY(map_rd(v, u, &g, 2));
        for (n = g.nblocks; n < sz; n++) v->bb[n >> 3] &= (B)~(1u << (n & 7));
        v->bbg = 0;
        TRY(meta_wr(v, gstart(u) + 2, v->bb));
        g.free_blocks += sz - g.nblocks;
        s.free_blocks += sz - g.nblocks;
        g.nblocks = sz;
        TRY(grp_wr(v, u, &g));
    }
    v->sb = s;
    memset(v->b1, 0, BS);                               /* (tx_commit no hace nada sin al menos un bloque) */
    TRY(meta_wr(v, 0, v->b1));
    TRY(tx_commit(v));
    /* 3. las copias del superbloque */
    memset(v->b1, 0, BS);
    memcpy(v->b1, &v->sb, sizeof v->sb);
    for (n = 1; n < v->sb.ngroups; n++) TRY(blk_wr(v, gstart(n), v->b1));
    return flush(v);
}

int bosfs_mount(struct bosfs *v, Q nsectors)
{
    struct bosfs_jhead *h = (struct bosfs_jhead *)v->b1;
    Q nb = nsectors / BOSFS_SPB, seq;
    D i, s;
    olvidar(v);
    v->ro = v->tx ? 0 : 1;
    if (blk_rd(v, 0, v->b1)) memset(v->b1, 0xFF, BS);
    memcpy(&v->sb, v->b1, sizeof v->sb);
    if (!sb_ok(&v->sb)) {                               /* danado (no vacio): la copia del grupo 1, solo para leer */
        static const char cero[8];
        if (!memcmp(v->sb.magic, cero, 8) || !memcmp(v->sb.magic, "BFS-BOS1", 8)) return BOSFS_EFMT;
        if (blk_rd(v, GB, v->b1)) return BOSFS_EFMT;
        memcpy(&v->sb, v->b1, sizeof v->sb);
        if (!sb_ok(&v->sb)) return BOSFS_EFMT;
        v->ro = 2;
    }
    if (v->sb.version != 2 || v->sb.feat_incompat) return BOSFS_EFMT;
    if (v->sb.feat_ro && !v->ro) v->ro = 4;
    if (v->hint >= v->sb.ngroups) v->hint = 0;
    if (v->ro) return 0;
    TRY(blk_rd(v, v->sb.jstart, h));                    /* ¿quedo una operacion a medias? */
    if (!memcmp(h->magic, "BOS-JRN2", 8) && h->seq == v->sb.jseq + 1 && h->n && h->n <= BOSFS_TXMAX) {
        for (i = 0; i < h->n; i++) TRY(blk_rd(v, v->sb.jstart + 1 + i, v->tx + (Q)i * BS));
        seq = h->seq;
        s = crc(0, &seq, 8);
        s = crc(s, h->blk, (Q)h->n * 8);
        if (crc(s, v->tx, (Q)h->n * BS) == h->sum) {    /* entera: repetirla. Si no cuadra, no alcanzo a pasar */
            D cero = h->n;
            for (i = 0; i < h->n; i++) {
                if (!h->blk[i]) cero = i;
                else TRY(blk_wr(v, h->blk[i], v->tx + (Q)i * BS));
            }
            if (cero == h->n) return BOSFS_ECORR;
            TRY(flush(v));
            TRY(blk_wr(v, 0, v->tx + (Q)cero * BS));
            TRY(flush(v));
            memcpy(&v->sb, v->tx + (Q)cero * BS, sizeof v->sb);
            if (!sb_ok(&v->sb)) return BOSFS_ECORR;
        }
    }
    if (nb && nb < v->sb.nblocks) v->ro = 3;            /* alguien achico la particion */
    else if (nb && aprovechable(nb) > v->sb.nblocks && crecer(v, aprovechable(nb))) {
        Q era;                                          /* no se pudo: como estaba */
        olvidar(v);
        if (blk_rd(v, 0, v->b1)) return BOSFS_EIO;
        memcpy(&v->sb, v->b1, sizeof v->sb);
        era = v->sb.nblocks;
        if (!sb_ok(&v->sb) || !era) return BOSFS_EIO;
    }
    return 0;
}

#else
/* Solo leer. Si quedo una operacion a medias en el diario no se escribe nada: sus bloques se dejan en v->tx y meta_rd
 * los usa en vez de los del disco, asi se ve lo mismo que vera el de 64 bits cuando la repita. */
int bosfs_mount(struct bosfs *v, Q nsectors)
{
    struct bosfs_jhead *h = (struct bosfs_jhead *)v->b1;
    Q seq;
    D i, n, s;
    (void)nsectors;
    olvidar(v);
    v->ro = 1;
    TRY(blk_rd(v, 0, v->b1));
    memcpy(&v->sb, v->b1, sizeof v->sb);
    if (!sb_ok(&v->sb) || v->sb.version != 2 || v->sb.feat_incompat) return BOSFS_EFMT;
    if (!v->tx) return 0;
    TRY(blk_rd(v, v->sb.jstart, h));
    n = h->n;
    seq = h->seq;
    if (memcmp(h->magic, "BOS-JRN2", 8) || seq != v->sb.jseq + 1 || !n || n > BOSFS_TXMAX) return 0;
    for (i = 0; i < n; i++) {
        v->txblk[i] = h->blk[i];
        TRY(blk_rd(v, v->sb.jstart + 1 + i, v->tx + (Q)i * BS));
    }
    s = crc(0, &seq, 8);
    s = crc(s, h->blk, (Q)n * 8);
    if (crc(s, v->tx, (Q)n * BS) != h->sum) return 0;   /* no alcanzo a pasar */
    v->ntx = n;
    if (tx_at(v, 0)) memcpy(&v->sb, tx_at(v, 0), sizeof v->sb);
    return sb_ok(&v->sb) ? 0 : BOSFS_EFMT;
}
#endif

#if defined(BFS_HOST) && !defined(BOSFS_RO)
/* ---- revisar: recorre todo y compara cada bloque y cada inodo con los mapas ---- */
struct ck { struct bosfs *v; B *blk, *ino; int err; char *msg; int max; };
static void ck_mal(struct ck *c, const char *a, Q n)
{
    if (c->err++ < 8 && c->msg) {
        size_t l = strlen(c->msg);
        snprintf(c->msg + l, (size_t)c->max - l, "%s (%llu); ", a, n);
    }
}
static void ck_usa(struct ck *c, Q start, Q len)
{
    Q i;
    for (i = start; i < start + len; i++) {
        if (i >= c->v->sb.nblocks) { ck_mal(c, "bloque fuera del disco", i); return; }
        if (c->blk[i]) ck_mal(c, "bloque usado dos veces", i);
        c->blk[i] = 1;
    }
}
struct ck_l { D *ino; int *type; int n, cap; };
static int ck_junta(void *ctx, const char *nm, int nl, D ino, int type, Q sz)
{
    struct ck_l *l = ctx;
    (void)nm; (void)nl; (void)sz;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->ino = realloc(l->ino, (size_t)l->cap * sizeof *l->ino);
        l->type = realloc(l->type, (size_t)l->cap * sizeof *l->type);
    }
    l->ino[l->n] = ino; l->type[l->n++] = type;
    return 0;
}
static void ck_ino(struct ck *c, D ino, int type, D parent, int prof)
{
    struct bosfs *v = c->v;
    struct bosfs_inode in;
    struct bosfs_ext e;
    Q tot = 0;
    D i, nx;
    if (ino / GI >= v->sb.ngroups || ino_rd(v, ino, &in)) { ck_mal(c, "inodo malo", ino); return; }
    if (c->ino[ino]++) { ck_mal(c, "inodo en dos carpetas", ino); return; }
    if (in.type != type) ck_mal(c, "tipo distinto en la carpeta", ino);
    if (in.parent != parent) ck_mal(c, "la carpeta de arriba no es la que dice", ino);
    v->xbno = 0;
    for (i = 0; i < in.next; i++) {
        if (ext_get(v, &in, i, &e)) { ck_mal(c, "tramo malo", ino); return; }
        ck_usa(c, e.start, e.len);
        tot += e.len;
    }
    nx = in.next > BOSFS_NEXT ? (in.next - BOSFS_NEXT + BOSFS_XEXT - 1) / BOSFS_XEXT : 0;
    for (i = 0; i < nx; i++) if (!xb_carga(v, in.xblock, i)) ck_usa(c, v->xbno, 1);
    if (!nx && in.xblock) ck_mal(c, "sobra un bloque de tramos", ino);
    if (tot != (in.size + BS - 1) / BS) ck_mal(c, "el tamano no cuadra con sus bloques", ino);
    if (in.ablock) ck_usa(c, in.ablock, 1);
    if (a_carga(v, &in)) ck_mal(c, "atributos danados", ino);
    if (type == BOSFS_T_DIR && prof < 200) {
        struct ck_l l = { 0, 0, 0, 0 };
        int k;
        if (bosfs_list(v, ino, ck_junta, &l)) ck_mal(c, "carpeta danada", ino);
        for (k = 0; k < l.n; k++) ck_ino(c, l.ino[k], l.type[k], ino, prof + 1);
        free(l.ino);
        free(l.type);
    }
}
int bosfs_check(struct bosfs *v, char *msg, int max)
{
    struct ck c;
    struct bosfs_group g;
    Q fb = 0, fi = 0;
    D n, i;
    memset(&c, 0, sizeof c);
    c.v = v; c.msg = msg; c.max = max;
    if (msg && max) msg[0] = 0;
    c.blk = calloc(v->sb.nblocks, 1);
    c.ino = calloc((size_t)v->sb.ngroups, GI);
    if (!c.blk || !c.ino) return -1;
    olvidar(v);
    c.ino[0] = 1;
    ck_ino(&c, BOSFS_ROOT, BOSFS_T_DIR, BOSFS_ROOT, 0);
    for (n = 0; n < v->sb.ngroups; n++) {
        D lb = 0, li = 0;
        ck_usa(&c, gstart(n), gfirst(n));
        if (grp_rd(v, n, &g)) { ck_mal(&c, "cabecera de grupo danada", n); continue; }
        if (g.nblocks != (n + 1 == v->sb.ngroups ? v->sb.nblocks - gstart(n) : GB)) ck_mal(&c, "tamano del grupo", n);
        if (map_rd(v, n, &g, 2)) { ck_mal(&c, "mapa de bloques danado", n); continue; }
        for (i = 0; i < GB; i++) {
            int u = i < g.nblocks ? c.blk[gstart(n) + i] : 1;
            if (bit(v->bb, i) != u) ck_mal(&c, u ? "bloque en uso y libre en el mapa" : "bloque marcado que nadie usa", gstart(n) + i);
            lb += !bit(v->bb, i);
        }
        if (map_rd(v, n, &g, 3)) { ck_mal(&c, "mapa de inodos danado", n); continue; }
        for (i = 0; i < GI; i++) {
            if (bit(v->bb, i) != (c.ino[(Q)n * GI + i] != 0)) ck_mal(&c, "inodo que no cuadra con el mapa", (Q)n * GI + i);
            li += !bit(v->bb, i);
        }
        if (lb != g.free_blocks || li != g.free_inodes) ck_mal(&c, "contadores del grupo", n);
        fb += lb; fi += li;
    }
    if (fb != v->sb.free_blocks || fi != v->sb.free_inodes) ck_mal(&c, "contadores del volumen", 0);
    free(c.blk);
    free(c.ino);
    return c.err;
}
#endif
