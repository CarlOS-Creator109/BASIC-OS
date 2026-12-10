/* inflate.h - descompresor gzip (deflate, RFC 1951/1952) para los modulos: sin malloc y CON LIMITES.
 * GPL-2.0-or-later.
 *
 * Es el de YAAI (estilo "tinf"/"puff"), con dos cosas mas porque aqui los datos vienen de la red:
 *   - nunca escribe fuera de [dst, dst+cap) ni lee fuera de la entrada (un paquete roto da -1, no pisa memoria)
 *   - comprueba el CRC-32 y el tamano del final del .gz
 *
 *   long n = gz_inflate(src, len, dst, cap);     // bytes descomprimidos, o -1 si esta roto / no cabe
 *   u32  t = gz_size(src, len);                  // tamano que dice el .gz (para pedir la memoria antes)
 *
 * Se incluye una vez, con u8/u16/u32 ya definidos. Usa unos 2.5 KB de .bss.
 */
#ifndef BOS_INFLATE_H
#define BOS_INFLATE_H

struct gz_tree { u16 cnt[16]; u16 sym[288]; };

static const u8 *gz_sp, *gz_se;
static u32 gz_tag;
static int gz_cnt, gz_bad;
static u8 *gz_dp, *gz_d0, *gz_de;

static int gz_bit(void)
{
    int b;
    if (!gz_cnt) {
        if (gz_sp >= gz_se) { gz_bad = 1; gz_tag = 0; }
        else gz_tag = *gz_sp++;
        gz_cnt = 8;
    }
    b = (int)(gz_tag & 1);
    gz_tag >>= 1;
    gz_cnt--;
    return b;
}

static u32 gz_bits(int n)
{
    u32 v = 0;
    int i;
    for (i = 0; i < n; i++)
        v |= (u32)gz_bit() << i;
    return v;
}

static void gz_build(struct gz_tree *t, const u8 *len, int num)
{
    u16 off[16];
    int i;
    for (i = 0; i < 16; i++) t->cnt[i] = 0;
    for (i = 0; i < num; i++) t->cnt[len[i]]++;
    t->cnt[0] = 0;
    off[0] = off[1] = 0;
    for (i = 1; i < 15; i++) off[i + 1] = (u16)(off[i] + t->cnt[i]);
    for (i = 0; i < num; i++)
        if (len[i]) t->sym[off[len[i]]++] = (u16)i;
}

static int gz_decode(const struct gz_tree *t)
{
    int sum = 0, cur = 0, len = 0;
    do {
        cur = 2 * cur + gz_bit();
        if (++len > 15 || gz_bad) return -1;
        sum += t->cnt[len];
        cur -= t->cnt[len];
    } while (cur >= 0);
    return t->sym[sum + cur];
}

static u8 gz_lb[30], gz_db[30];
static u16 gz_lbase[30], gz_dbase[30];

static void gz_bb(u8 *bits, u16 *base, int delta, int first)
{
    int i, sum;
    for (i = 0; i < delta; i++) bits[i] = 0;
    for (i = 0; i < 30 - delta; i++) bits[i + delta] = (u8)(i / delta);
    for (i = 0, sum = first; i < 30; i++) { base[i] = (u16)sum; sum += 1 << bits[i]; }
}

static int gz_block(const struct gz_tree *lt, const struct gz_tree *dt)
{
    for (;;) {
        int sym = gz_decode(lt);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (gz_dp >= gz_de) return -1;
            *gz_dp++ = (u8)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            int length, dist, i;
            const u8 *from;
            sym -= 257;
            if (sym >= 29) return -1;
            length = (int)gz_lbase[sym] + (int)gz_bits(gz_lb[sym]);
            sym = gz_decode(dt);
            if (sym < 0 || sym >= 30) return -1;
            dist = (int)gz_dbase[sym] + (int)gz_bits(gz_db[sym]);
            if (dist > gz_dp - gz_d0 || length > gz_de - gz_dp) return -1;
            from = gz_dp - dist;
            for (i = 0; i < length; i++) gz_dp[i] = from[i];
            gz_dp += length;
        }
        if (gz_bad) return -1;
    }
}

static struct gz_tree gz_tl, gz_td, gz_tc;

/* deflate crudo: bytes escritos o -1 */
static long gz_raw(const u8 *src, u32 n, u8 *dst, u32 cap, const u8 **fin)
{
    static const u8 clc[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int final;
    gz_sp = src; gz_se = src + n; gz_cnt = 0; gz_bad = 0;
    gz_dp = gz_d0 = dst; gz_de = dst + cap;
    gz_bb(gz_lb, gz_lbase, 4, 3);
    gz_lb[28] = 0;
    gz_lbase[28] = 258;
    gz_bb(gz_db, gz_dbase, 2, 1);
    do {
        int type;
        final = gz_bit();
        type = (int)gz_bits(2);
        if (type == 0) {
            u32 len;
            gz_cnt = 0;
            if (gz_se - gz_sp < 4) return -1;
            len = gz_sp[0] | ((u32)gz_sp[1] << 8);
            gz_sp += 4;
            if (len > (u32)(gz_se - gz_sp) || len > (u32)(gz_de - gz_dp)) return -1;
            while (len--) *gz_dp++ = *gz_sp++;
        } else if (type == 1) {
            u8 l[288 + 30];
            int i;
            for (i = 0; i < 144; i++) l[i] = 8;
            for (; i < 256; i++) l[i] = 9;
            for (; i < 280; i++) l[i] = 7;
            for (; i < 288; i++) l[i] = 8;
            for (i = 0; i < 30; i++) l[288 + i] = 5;
            gz_build(&gz_tl, l, 288);
            gz_build(&gz_td, l + 288, 30);
            if (gz_block(&gz_tl, &gz_td) < 0) return -1;
        } else if (type == 2) {
            u8 l[320];
            int hlit = (int)gz_bits(5) + 257, hdist = (int)gz_bits(5) + 1, hclen = (int)gz_bits(4) + 4;
            int i, num = 0;
            if (hlit > 286 || hdist > 30) return -1;
            for (i = 0; i < 19; i++) l[i] = 0;
            for (i = 0; i < hclen; i++) l[clc[i]] = (u8)gz_bits(3);
            gz_build(&gz_tc, l, 19);
            while (num < hlit + hdist) {
                int sym = gz_decode(&gz_tc), rep, val = 0;
                if (sym < 0) return -1;
                if (sym < 16) { l[num++] = (u8)sym; continue; }
                if (sym == 16) {
                    if (!num) return -1;
                    val = l[num - 1];
                    rep = 3 + (int)gz_bits(2);
                } else if (sym == 17) {
                    rep = 3 + (int)gz_bits(3);
                } else {
                    rep = 11 + (int)gz_bits(7);
                }
                if (num + rep > hlit + hdist) return -1;
                while (rep--) l[num++] = (u8)val;
            }
            gz_build(&gz_tl, l, hlit);
            gz_build(&gz_td, l + hlit, hdist);
            if (gz_block(&gz_tl, &gz_td) < 0) return -1;
        } else {
            return -1;
        }
        if (gz_bad) return -1;
    } while (!final);
    if (fin) *fin = gz_sp;
    return (long)(gz_dp - dst);
}

static u32 gz_crc32(const u8 *p, u32 n)
{
    static u32 tab[256];
    u32 c = 0xFFFFFFFFu, i;
    if (!tab[1])
        for (i = 0; i < 256; i++) {
            u32 k = i, j;
            for (j = 0; j < 8; j++) k = (k & 1) ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            tab[i] = k;
        }
    for (i = 0; i < n; i++) c = tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static int gz_is(const u8 *s, u32 n) { return n >= 18 && s[0] == 0x1F && s[1] == 0x8B && s[2] == 8; }

/* tamano descomprimido que dice el final del .gz (modulo 4 GB) */
static u32 gz_size(const u8 *s, u32 n)
{
    if (!gz_is(s, n)) return 0;
    return s[n - 4] | ((u32)s[n - 3] << 8) | ((u32)s[n - 2] << 16) | ((u32)s[n - 1] << 24);
}

/* .gz completo -> dst. Bytes, o -1 (no es gzip, roto, no cabe o el CRC no cuadra) */
static long gz_inflate(const u8 *s, u32 n, u8 *dst, u32 cap)
{
    u32 p = 10, crc, isz;
    u8 fl;
    long r;
    const u8 *fin = 0;
    if (!gz_is(s, n)) return -1;
    fl = s[3];
    if (fl & 4) { if (p + 2 > n) return -1; p += 2 + (s[p] | ((u32)s[p + 1] << 8)); }     /* FEXTRA */
    if (fl & 8) { while (p < n && s[p]) p++; p++; }                                      /* FNAME */
    if (fl & 16) { while (p < n && s[p]) p++; p++; }                                     /* FCOMMENT */
    if (fl & 2) p += 2;                                                                  /* FHCRC */
    if (p + 8 > n) return -1;
    r = gz_raw(s + p, n - p - 8, dst, cap, &fin);
    if (r < 0) return -1;
    crc = s[n - 8] | ((u32)s[n - 7] << 8) | ((u32)s[n - 6] << 16) | ((u32)s[n - 5] << 24);
    isz = gz_size(s, n);
    if ((u32)r != isz || gz_crc32(dst, (u32)r) != crc) return -1;
    return r;
}

#endif
