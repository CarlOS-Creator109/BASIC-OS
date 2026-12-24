/* x509.h - parser de certificados X.509 (DER) y verificación de firmas/cadena para el TLS de BN. */
#ifndef BN_X509_H
#define BN_X509_H
#include "crypto.h"

enum { SIG_RSA_PKCS1 = 1, SIG_ECDSA = 2, SIG_RSA_PSS = 3 };

typedef struct {
    const u8 *tbs; int tbs_len;             /* tbsCertificate en crudo (lo que se firma) */
    int sig_alg;                            /* SIG_* del algoritmo de la firma del cert */
    int sig_hash;                           /* 32/48/64 (SHA-256/384/512) */
    const u8 *sig; int sig_len;             /* valor de la firma (contenido del BIT STRING) */
    int key_rsa;                            /* 1 = clave pública RSA, 0 = EC (ver key_curve) */
    int key_curve;                          /* EC: 256 = P-256, 384 = P-384, 0 = no es EC */
    const u8 *n; int nlen; const u8 *e; int elen;   /* RSA */
    u8 ec[96];                              /* EC: X||Y (32+32 en P-256, 48+48 en P-384) */
    const u8 *issuer; int issuer_len;       /* Name DER del emisor */
    const u8 *subject; int subject_len;     /* Name DER del sujeto */
    const u8 *san; int san_len;             /* extensión SubjectAltName (contenido), 0 si no hay */
    u32 desde, hasta;                       /* validez: segundos UTC desde 1970 (0xFFFFFFFF = mas alla de 2106) */
    int is_ca;                              /* basicConstraints CA=TRUE */
    int unsupported;                        /* clave pública con curva/algoritmo que BN no soporta (P-521, Ed25519...) */
} cert;

/* parsea un cert DER. 0 = ok, <0 = error */
int x509_parse(const u8 *der, int len, cert *c);
/* verifica la firma de 'c' con la clave pública de 'ca' (sobre c->tbs).
   1 = firma válida, 0 = INVÁLIDA, -1 = no se puede comprobar (curva/algoritmo no soportados: P-521, Ed25519) */
int x509_check_sig(const cert *c, const cert *ca);
/* ¿el host casa con algún dNSName del SAN (con comodín *.) ? 1 = sí */
int x509_match_host(const cert *c, const char *host);

#endif
