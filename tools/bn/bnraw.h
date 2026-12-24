/* bnraw.h - pedir una URL a BN desde un programa ("@bnm raw 0x<direccion de struct bnraw>").
 * BN escribe la respuesta COMPLETA (cabeceras + cuerpo, ya sin "chunked") en buf, sin imprimir nada, y deja la IP
 * del DHCP en la caché: si el programa la vuelve a pasar, BN no repite el DHCP.
 * Si BN no da servicio (sin tarjeta, sin DHCP o no pudo con la peticion), BNM pasa a iPXE de reserva igual que
 * en "@bnm fetch", copia el cuerpo a buf y deja hdrlen = 0 y status = 200 (iPXE no entrega las cabeceras).
 * Los punteros van como u64 para que la estructura sea igual en 32 y 64 bits. */
#ifndef BNRAW_H
#define BNRAW_H
#define BNRAW_MAGIC 0x51524E42u          /* 'BNRQ' */
enum { BNRAW_OK = 0, BNRAW_NONIC, BNRAW_NODHCP, BNRAW_FAIL, BNRAW_SMALL,
       BNRAW_CERT };                     /* 0008: el certificado del servidor no es de fiar (no se intenta por iPXE) */
struct bnraw {
    unsigned int magic, size;            /* BNRAW_MAGIC, sizeof(struct bnraw) */
    unsigned long long method;           /* "GET", "POST"; "TCP" y "DNS" (anillo 3); "TCP-ABRE", "TCP-MANDA",
                                          * "TCP-LEE", "TCP-CIERRA": una conexion que sigue abierta (ver bn.c) */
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
    /* --- de aqui para abajo, campos nuevos: BN mira "size" antes de leerlos --- */
    unsigned long long prog, proguser;   /* bnraw_prog opcional (0 = ninguno) y su primer argumento */
};

/* Progreso. La peticion bloquea al programa que la pide, asi que sin esto la ventana se queda tal cual y el que
 * mira no sabe si esta bajando algo o si ya acabo (lo que le paso a Nomura con COSMOS en la Main-0002).
 * BN llama a prog unas 6 veces por segundo mientras sube o baja, con "done" bytes de "total" (total = 0 si el
 * servidor no dijo cuanto pesa). phase: BNRAW_BAJA o BNRAW_SUBE; last = 1 en la ultima llamada de esa fase.
 * Tiene que volver pronto: dibujar y ya. Si devuelve != 0, BN corta la transferencia (el usuario canceló). */
enum { BNRAW_BAJA = 0, BNRAW_SUBE = 1 };
typedef int (*bnraw_prog)(void *user, int phase, unsigned done, unsigned total, int last);

/* tamano de la primera version (sin prog): BN sigue aceptando structs de ese tamano */
#define BNRAW_SIZE_V1 ((unsigned)__builtin_offsetof(struct bnraw, prog))
#endif
