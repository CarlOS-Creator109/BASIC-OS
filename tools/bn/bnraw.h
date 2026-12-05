/* bnraw.h - pedir una URL a BN desde un programa ("@bnm raw 0x<direccion de struct bnraw>").
 * BN escribe la respuesta COMPLETA (cabeceras + cuerpo, ya sin "chunked") en buf, sin imprimir nada, y deja la IP
 * del DHCP en la caché: si el programa la vuelve a pasar, BN no repite el DHCP.
 * Si BN no da servicio (sin tarjeta, sin DHCP o no pudo con la peticion), BNM pasa a iPXE de reserva igual que
 * en "@bnm fetch", copia el cuerpo a buf y deja hdrlen = 0 y status = 200 (iPXE no entrega las cabeceras).
 * Los punteros van como u64 para que la estructura sea igual en 32 y 64 bits. */
#ifndef BNRAW_H
#define BNRAW_H
#define BNRAW_MAGIC 0x51524E42u          /* 'BNRQ' */
enum { BNRAW_OK = 0, BNRAW_NONIC, BNRAW_NODHCP, BNRAW_FAIL, BNRAW_SMALL };
struct bnraw {
    unsigned int magic, size;            /* BNRAW_MAGIC, sizeof(struct bnraw) */
    unsigned long long method;           /* "GET" o "POST" */
    unsigned long long url;              /* "http://..." o "https://..." */
    unsigned long long body;             /* POST: cuerpo y su tipo (0 = application/octet-stream) */
    unsigned long long ctype;
    unsigned int bodylen, cap;           /* cap: tamano de buf */
    unsigned long long buf;              /* aqui deja la respuesta */
    unsigned int len, hdrlen;            /* bytes escritos; el cuerpo empieza en buf + hdrlen */
    int status, err;                     /* codigo HTTP; BNRAW_* */
    unsigned int ip, mask, gw, dns;      /* cache del DHCP (entrada y salida; ip = 0: hacer DHCP) */
    unsigned int ms_nic, ms_http, ms_total, spare;   /* tiempos (diagnostico) */
    unsigned char gwmac[6], gwmac_ok, pad;          /* cache de la MAC del gateway: evita el ARP en cada peticion */
    unsigned long long nicbank;          /* banco donde BN dejo la tarjeta andando (0 = no hay). Al terminar, el
                                          * programa manda "@bnm raw-close 0x<struct>" para apagarla y liberarlo */
};
#endif
