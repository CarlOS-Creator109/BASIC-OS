/* inflate.c - descompresor deflate (RFC 1951) con cabeceras zlib (1950) y gzip (1952) para la libc de BASIC-OS.
 * Decodificador canonico de Huffman al estilo de "puff" (Mark Adler): pequeno y sin tablas grandes. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <zlib.h>

struct st {
    const unsigned char *in; size_t inlen, inpos;
    unsigned char *out; size_t outlen, outcap;
    unsigned bitbuf; int bitcnt;
    int err;
};

static int grow(struct st *s, size_t need)
{
    unsigned char *n;
    size_t cap = s->outcap ? s->outcap : 4096;
    while (cap < s->outlen + need) cap *= 2;
    if (cap == s->outcap) return 0;
    n = realloc(s->out, cap);
    if (!n) { s->err = Z_MEM_ERROR; return -1; }
    s->out = n; s->outcap = cap;
    return 0;
}

static int bits(struct st *s, int need)
{
    unsigned v = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->inpos >= s->inlen) { s->err = Z_DATA_ERROR; return 0; }
        v |= (unsigned)s->in[s->inpos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = v >> need;
    s->bitcnt -= need;
    return (int)(v & ((1u << need) - 1));
}

struct huff { short count[16]; short sym[320]; };

static int decode(struct st *s, const struct huff *h)
{
    int code = 0, first = 0, index = 0, len, count;
    for (len = 1; len <= 15; len++) {
        code |= bits(s, 1);
        if (s->err) return -1;
        count = h->count[len];
        if (code - count < first) return h->sym[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    s->err = Z_DATA_ERROR;
    return -1;
}

static int construct(struct huff *h, const short *length, int n)
{
    int sym, len, left;
    short offs[16];
    for (len = 0; len <= 15; len++) h->count[len] = 0;
    for (sym = 0; sym < n; sym++) h->count[length[sym]]++;
    if (h->count[0] == n) return 0;
    left = 1;
    for (len = 1; len <= 15; len++) { left <<= 1; left -= h->count[len]; if (left < 0) return left; }
    offs[1] = 0;
    for (len = 1; len < 15; len++) offs[len + 1] = offs[len] + h->count[len];
    for (sym = 0; sym < n; sym++) if (length[sym]) h->sym[offs[length[sym]]++] = (short)sym;
    return left;
}

static const short lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const short lext[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const short dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const short dext[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

static int codes(struct st *s, const struct huff *lc, const struct huff *dc)
{
    for (;;) {
        int sym = decode(s, lc);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (grow(s, 1)) return -1;
            s->out[s->outlen++] = (unsigned char)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            size_t len, dist;
            sym -= 257;
            if (sym >= 29) { s->err = Z_DATA_ERROR; return -1; }
            len = (size_t)(lbase[sym] + bits(s, lext[sym]));
            sym = decode(s, dc);
            if (sym < 0 || sym >= 30) { s->err = Z_DATA_ERROR; return -1; }
            dist = (size_t)(dbase[sym] + bits(s, dext[sym]));
            if (s->err) return -1;
            if (dist > s->outlen) { s->err = Z_DATA_ERROR; return -1; }
            if (grow(s, len)) return -1;
            while (len--) { s->out[s->outlen] = s->out[s->outlen - dist]; s->outlen++; }
        }
    }
}

static int stored(struct st *s)
{
    unsigned len;
    s->bitbuf = 0; s->bitcnt = 0;
    if (s->inpos + 4 > s->inlen) { s->err = Z_DATA_ERROR; return -1; }
    len = s->in[s->inpos] | (unsigned)s->in[s->inpos + 1] << 8;
    if ((s->in[s->inpos + 2] | (unsigned)s->in[s->inpos + 3] << 8) != (~len & 0xffff)) { s->err = Z_DATA_ERROR; return -1; }
    s->inpos += 4;
    if (s->inpos + len > s->inlen) { s->err = Z_DATA_ERROR; return -1; }
    if (grow(s, len)) return -1;
    memcpy(s->out + s->outlen, s->in + s->inpos, len);
    s->outlen += len; s->inpos += len;
    return 0;
}

static int fixed(struct st *s)
{
    static struct huff lc, dc;
    static int done;
    if (!done) {
        short l[288];
        int i;
        for (i = 0; i < 144; i++) l[i] = 8;
        for (; i < 256; i++) l[i] = 9;
        for (; i < 280; i++) l[i] = 7;
        for (; i < 288; i++) l[i] = 8;
        construct(&lc, l, 288);
        for (i = 0; i < 30; i++) l[i] = 5;
        construct(&dc, l, 30);
        done = 1;
    }
    return codes(s, &lc, &dc);
}

static int dynamic(struct st *s)
{
    static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    short lengths[320];
    struct huff lc, dc;
    int nlen = bits(s, 5) + 257, ndist = bits(s, 5) + 1, ncode = bits(s, 4) + 4, i, sym, len;
    if (s->err || nlen > 286 || ndist > 30) { s->err = Z_DATA_ERROR; return -1; }
    for (i = 0; i < ncode; i++) lengths[order[i]] = (short)bits(s, 3);
    for (; i < 19; i++) lengths[order[i]] = 0;
    if (s->err || construct(&lc, lengths, 19) != 0) { s->err = Z_DATA_ERROR; return -1; }
    i = 0;
    while (i < nlen + ndist) {
        sym = decode(s, &lc);
        if (sym < 0) return -1;
        if (sym < 16) lengths[i++] = (short)sym;
        else {
            len = 0;
            if (sym == 16) { if (!i) { s->err = Z_DATA_ERROR; return -1; } len = lengths[i - 1]; sym = 3 + bits(s, 2); }
            else if (sym == 17) sym = 3 + bits(s, 3);
            else sym = 11 + bits(s, 7);
            if (s->err || i + sym > nlen + ndist) { s->err = Z_DATA_ERROR; return -1; }
            while (sym--) lengths[i++] = (short)len;
        }
    }
    if (!lengths[256]) { s->err = Z_DATA_ERROR; return -1; }
    i = construct(&lc, lengths, nlen);
    if (i < 0 || (i > 0 && nlen - lc.count[0] != 1)) { s->err = Z_DATA_ERROR; return -1; }
    i = construct(&dc, lengths + nlen, ndist);
    if (i < 0 || (i > 0 && ndist - dc.count[0] != 1)) { s->err = Z_DATA_ERROR; return -1; }
    return codes(s, &lc, &dc);
}

static int raw(struct st *s)
{
    int last, type, r;
    do {
        last = bits(s, 1);
        type = bits(s, 2);
        if (s->err) return -1;
        r = type == 0 ? stored(s) : type == 1 ? fixed(s) : type == 2 ? dynamic(s) : (s->err = Z_DATA_ERROR, -1);
        if (r) return -1;
    } while (!last);
    return 0;
}

int bos_inflate(const unsigned char *in, size_t inlen, int fmt, unsigned char **out, size_t *outlen)
{
    struct st s;
    memset(&s, 0, sizeof s);
    s.in = in; s.inlen = inlen;
    if (fmt < 0) fmt = (inlen >= 2 && in[0] == 0x1f && in[1] == 0x8b) ? 2 : 1;
    if (fmt == 2) {                                   /* gzip */
        int flg;
        if (inlen < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) return Z_DATA_ERROR;
        flg = in[3]; s.inpos = 10;
        if (flg & 4) { if (s.inpos + 2 > inlen) return Z_DATA_ERROR; s.inpos += 2 + (in[s.inpos] | (size_t)in[s.inpos + 1] << 8); }
        if (flg & 8) { while (s.inpos < inlen && in[s.inpos]) s.inpos++; s.inpos++; }
        if (flg & 16) { while (s.inpos < inlen && in[s.inpos]) s.inpos++; s.inpos++; }
        if (flg & 2) s.inpos += 2;
        if (s.inpos >= inlen) return Z_DATA_ERROR;
    } else if (fmt == 1) {                            /* zlib */
        if (inlen < 6 || (in[0] & 15) != 8 || ((in[0] << 8) | in[1]) % 31) return Z_DATA_ERROR;
        s.inpos = 2;
    }
    if (raw(&s)) { free(s.out); return s.err ? s.err : Z_DATA_ERROR; }
    *out = s.out ? s.out : malloc(1);
    *outlen = s.outlen;
    return Z_OK;
}

/* ---- interfaz de zlib: se descomprime todo en la primera llamada y se entrega por partes ---- */
struct zst { int fmt; unsigned char *buf; size_t len, pos; int done; };

int inflateInit2(z_streamp z, int wb)
{
    struct zst *st = calloc(1, sizeof *st);
    if (!st) return Z_MEM_ERROR;
    st->fmt = wb < 0 ? 0 : wb > 31 ? -1 : wb > 15 ? 2 : 1;
    z->state = st; z->total_in = z->total_out = 0; z->msg = 0;
    return Z_OK;
}

int inflateReset(z_streamp z)
{
    struct zst *st = z->state;
    if (!st) return Z_STREAM_ERROR;
    free(st->buf); st->buf = 0; st->len = st->pos = 0; st->done = 0;
    return Z_OK;
}

int inflate(z_streamp z, int flush)
{
    struct zst *st = z->state;
    size_t n;
    (void)flush;
    if (!st) return Z_STREAM_ERROR;
    if (!st->done) {                    /* se espera la entrada completa en la primera llamada */
        int r = bos_inflate(z->next_in, z->avail_in, st->fmt, &st->buf, &st->len);
        if (r != Z_OK) { z->msg = "datos deflate no validos"; return r; }
        z->total_in += z->avail_in; z->next_in += z->avail_in; z->avail_in = 0;
        st->done = 1;
    }
    n = st->len - st->pos;
    if (n > z->avail_out) n = z->avail_out;
    memcpy(z->next_out, st->buf + st->pos, n);
    st->pos += n; z->next_out += n; z->avail_out -= (uInt)n; z->total_out += n;
    return st->pos == st->len ? Z_STREAM_END : (n ? Z_OK : Z_BUF_ERROR);
}

int inflateEnd(z_streamp z)
{
    struct zst *st = z->state;
    if (st) { free(st->buf); free(st); }
    z->state = 0;
    return Z_OK;
}

/* ---- gz*: lee el archivo entero; si es gzip lo descomprime ---- */
struct gz { unsigned char *buf; size_t len, pos; };

gzFile gzopen(const char *path, const char *mode)
{
    FILE *f;
    struct gz *g;
    unsigned char *data = 0;
    size_t len = 0, cap = 0, n;
    if (mode && mode[0] != 'r') { errno = ENOSYS; return 0; }
    f = fopen(path, "rb");
    if (!f) return 0;
    for (;;) {
        if (len + 4096 > cap) {
            unsigned char *nd = realloc(data, cap = cap ? cap * 2 : 65536);
            if (!nd) { free(data); fclose(f); errno = ENOMEM; return 0; }
            data = nd;
        }
        n = fread(data + len, 1, cap - len, f);
        if (!n) break;
        len += n;
    }
    fclose(f);
    g = calloc(1, sizeof *g);
    if (!g) { free(data); return 0; }
    if (len >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        if (bos_inflate(data, len, 2, &g->buf, &g->len) != Z_OK) { free(data); free(g); errno = EIO; return 0; }
        free(data);
    } else { g->buf = data; g->len = len; }
    return g;
}

int gzread(gzFile f, void *buf, unsigned len)
{
    struct gz *g = f;
    size_t n = g->len - g->pos;
    if (n > len) n = len;
    memcpy(buf, g->buf + g->pos, n);
    g->pos += n;
    return (int)n;
}

int gzgetc(gzFile f) { struct gz *g = f; return g->pos < g->len ? g->buf[g->pos++] : -1; }

char *gzgets(gzFile f, char *buf, int len)
{
    struct gz *g = f;
    int i = 0;
    if (len < 1 || g->pos >= g->len) return 0;
    while (i < len - 1 && g->pos < g->len) {
        char c = (char)g->buf[g->pos++];
        buf[i++] = c;
        if (c == '\n') break;
    }
    buf[i] = 0;
    return buf;
}

int gzeof(gzFile f) { struct gz *g = f; return g->pos >= g->len; }
int gzclose(gzFile f) { struct gz *g = f; if (!g) return -1; free(g->buf); free(g); return 0; }
