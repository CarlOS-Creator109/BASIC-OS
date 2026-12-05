/* sha256.h - SHA-256 en una cabecera, para quien lo necesite dentro de BASIC-OS. GPL-2.0-or-later.
 *
 * Lo usan el kernel (la clave de sudo, en user.c) y PKG (comprobar lo que baja del hub contra la lista).
 * Antes cada uno llevaba su propia copia; esta es la misma para los dos. BN tiene la suya aparte
 * (tools/bn/crypto.c), que ademas hace HMAC y va en un modulo distinto.
 *
 * Solo hace falta memset y memcpy. Se incluye una vez por unidad de compilacion:
 *     #include "sha256.h"
 *     char hex[65];
 *     sha256_hex(datos, n, hex);          // 64 letras minusculas y el 0 final
 */
#ifndef SHA256_H
#define SHA256_H

typedef unsigned char      sha_u8;
typedef unsigned int       sha_u32;
typedef unsigned long long sha_u64;

void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);

static const sha_u32 sha_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };

#define SHA_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(sha_u32 *h, const sha_u8 *p)
{
    sha_u32 w[64], a, b, c, d, e, f, g, hh, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = (sha_u32)p[i * 4] << 24 | (sha_u32)p[i * 4 + 1] << 16 | (sha_u32)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        sha_u32 s0 = SHA_ROR(w[i - 15], 7) ^ SHA_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        sha_u32 s1 = SHA_ROR(w[i - 2], 17) ^ SHA_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (i = 0; i < 64; i++) {
        t1 = hh + (SHA_ROR(e, 6) ^ SHA_ROR(e, 11) ^ SHA_ROR(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
        t2 = (SHA_ROR(a, 2) ^ SHA_ROR(a, 13) ^ SHA_ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

/* out: 65 bytes (64 letras y el 0) */
static void sha256_hex(const sha_u8 *data, sha_u32 n, char *out)
{
    sha_u32 h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    sha_u8 tail[128];
    sha_u32 i, j, full = n / 64, rem = n % 64, tl;
    static const char hx[] = "0123456789abcdef";
    for (i = 0; i < full; i++)
        sha256_block(h, data + i * 64);
    memset(tail, 0, sizeof tail);
    memcpy(tail, data + full * 64, rem);
    tail[rem] = 0x80;
    tl = rem < 56 ? 64 : 128;
    {
        sha_u64 bits = (sha_u64)n * 8;
        for (i = 0; i < 8; i++)
            tail[tl - 1 - i] = (sha_u8)(bits >> (8 * i));
    }
    sha256_block(h, tail);
    if (tl == 128)
        sha256_block(h, tail + 64);
    for (i = 0; i < 8; i++)
        for (j = 0; j < 8; j++)
            out[i * 8 + j] = hx[(h[i] >> (28 - 4 * j)) & 15];
    out[64] = 0;
}

#endif
