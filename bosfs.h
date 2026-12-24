/* bosfs.h - BOSFS ("BoFS"), el sistema de archivos de BASIC-OS desde la 0008. Diseño y razones: docs/BOSFS.md
 *
 * Bloques de 4 KB en grupos de 32768 (128 MB). Cada grupo empieza igual (S = grupo * 32768):
 *   S+0 superbloque o su copia, S+1 cabecera del grupo, S+2 mapa de bloques, S+3 mapa de inodos,
 *   S+4..S+259 tabla de inodos (2048 de 512 bytes), S+260... datos. En el grupo 0, primero va el diario (130 bloques).
 * Crece agregando grupos. Metadatos con diario y CRC32C. Atributos en cada archivo. Fechas de verdad.
 * El mismo codigo va en el kernel (el de 32 bits, solo la parte que lee) y en Linux (tools/mkbfs). GPL-2.0-or-later. */
#ifndef BOSFS_H
#define BOSFS_H

#define BOSFS_BS      4096u
#define BOSFS_SPB     8u                    /* sectores de 512 por bloque */
#define BOSFS_ROOT    1u
#define BOSFS_GB      32768u                /* bloques por grupo */
#define BOSFS_GI      2048u                 /* inodos por grupo */
#define BOSFS_GMETA   260u                  /* bloques de metadatos al principio de cada grupo */
#define BOSFS_GMIN    1024u                 /* el ultimo grupo, minimo */
#define BOSFS_JBLOCKS 130u
#define BOSFS_TXMAX   128u                  /* bloques de metadatos que puede cambiar una operacion */
#define BOSFS_NEXT    12u                   /* tramos en el inodo */
#define BOSFS_XEXT    255u                  /* tramos en cada bloque extra (van encadenados) */
#define BOSFS_NAMEMAX 255u
#define BOSFS_AMAX    4088u                 /* bytes de atributos por archivo */
#define BOSFS_ANAME   63u                   /* letras del nombre de un atributo */

#define BOSFS_T_FREE  0
#define BOSFS_T_FILE  1
#define BOSFS_T_DIR   2

/* tipos de atributo */
#define BOSFS_A_TEXT  1                     /* UTF-8 */
#define BOSFS_A_INT   2                     /* entero con signo de 64 bits */
#define BOSFS_A_TIME  3                     /* segundos desde 1970, UTC */
#define BOSFS_A_BYTES 4

/* errores: del -1 al -11, los mismos de bfs.h */
#define BOSFS_EIO      -1
#define BOSFS_ENOENT   -2
#define BOSFS_EFMT     -3
#define BOSFS_ENOSPC   -4
#define BOSFS_EEXIST   -5
#define BOSFS_ENOTDIR  -6
#define BOSFS_EISDIR   -7
#define BOSFS_ENOTEMPTY -8
#define BOSFS_ENAME    -9
#define BOSFS_E2BIG    -10
#define BOSFS_EBUSY    -11
#define BOSFS_EROFS    -12                  /* montado solo para leer (ver bosfs.ro) */
#define BOSFS_ECORR    -13                  /* una suma no cuadra: metadatos danados */
#define BOSFS_ENOATTR  -14

typedef unsigned char bos_u8;
typedef unsigned short bos_u16;
typedef unsigned int bos_u32;
typedef unsigned long long bos_u64;

struct bosfs_super {                        /* 256 bytes */
    char magic[8];                          /* "BOSFS-02" */
    bos_u32 version, bsize;
    bos_u64 nblocks;
    bos_u32 group_blocks, ngroups;
    bos_u32 inodes_group, isize;
    bos_u64 free_blocks, free_inodes;
    bos_u64 jstart, jblocks, jseq;
    bos_u64 mtime;
    bos_u32 state;                          /* sin usar por ahora (1) */
    bos_u32 feat_compat, feat_ro, feat_incompat;   /* desconocidos: igual / solo leer / no montar */
    bos_u8 uuid[16];
    char label[32];
    bos_u8 spare[100];
    bos_u32 sum;                            /* CRC32C de lo anterior */
};
struct bosfs_group {                        /* 64 bytes */
    char magic[4];                          /* "BGRP" */
    bos_u32 index, nblocks;
    bos_u32 free_blocks, free_inodes;
    bos_u32 bmap_sum, imap_sum;
    bos_u8 spare[32];
    bos_u32 sum;
};
struct bosfs_ext { bos_u64 start; bos_u32 len, pad; };          /* 16 bytes */
struct bosfs_inode {                        /* 512 bytes */
    bos_u16 type, mode, uid, gid;
    bos_u32 parent, nlink;
    bos_u64 size, mtime, ctime;
    bos_u64 xblock;                         /* primer bloque de tramos extra (0 = no hay) */
    bos_u64 ablock;                         /* bloque de atributos (0 = estan en attrs) */
    bos_u32 next, sum;                      /* tramos usados; CRC32C con este campo en 0 */
    struct bosfs_ext ext[BOSFS_NEXT];
    bos_u8 attrs[256];
};
struct bosfs_xhead { bos_u64 nextblk; bos_u32 n, sum; };        /* y siguen 255 tramos */
struct bosfs_ahead { bos_u32 len, sum; };                       /* bloque de atributos: cabecera y las entradas */
struct bosfs_attr { bos_u8 type, nlen; bos_u16 vlen; };         /* + nombre + valor, a multiplo de 4; type 0 = fin */
struct bosfs_dirent { bos_u32 ino; bos_u16 rec; bos_u8 nlen, type; };   /* + nombre; rec multiplo de 8 */
struct bosfs_jhead { char magic[8]; bos_u64 seq; bos_u32 n, sum; bos_u64 blk[BOSFS_TXMAX]; };

struct bosfs {
    int (*rd)(void *ctx, bos_u64 lba, bos_u32 nsec, void *buf);
    int (*wr)(void *ctx, bos_u64 lba, bos_u32 nsec, const void *buf);
    int (*flush)(void *ctx);                /* que lo escrito ya este en el disco (0 = no se puede pedir) */
    void *ctx;
    bos_u64 now;                            /* hora UTC en segundos: la pone quien llama */
    bos_u32 seed[4];                        /* para el uuid al dar formato */
    struct bosfs_super sb;
    int ro;                                 /* 0 escribe; 1 sin diario; 2 superbloque danado (se usa la copia);
                                               3 la particion es mas chica que el volumen; 4 formato mas nuevo;
                                               5 fallo una escritura: hay que montar otra vez */
    bos_u8 *tx;                             /* memoria para la operacion: BOSFS_TXMAX bloques (la pone quien monta) */
    bos_u64 txblk[BOSFS_TXMAX];
    bos_u32 ntx;
    int txdata;                             /* esta operacion escribio datos */
    bos_u32 hint;                           /* grupo donde empezar a buscar */
    bos_u32 bbg;                            /* grupo + 1 del mapa que esta en bb (0 = ninguno) */
    bos_u64 xbno;                           /* bloque de tramos que esta en xb (0 = ninguno) */
    bos_u64 xhead; bos_u32 xidx;            /* de que archivo (su xblock) y cual de la cadena */
    bos_u32 alen;                           /* bytes de atributos en ab */
    bos_u8 b1[BOSFS_BS], bb[BOSFS_BS], ib[BOSFS_BS], db[BOSFS_BS], xb[BOSFS_BS], ab[BOSFS_BS];
};

typedef int (*bosfs_dir_cb)(void *ctx, const char *name, int nlen, bos_u32 ino, int type, bos_u64 size);
typedef int (*bosfs_attr_cb)(void *ctx, const char *name, int nlen, int type, const void *val, int vlen);
typedef int (*bosfs_find_cb)(void *ctx, const char *path);

int  bosfs_mkfs(struct bosfs *v, bos_u64 nsectors, const char *label);
int  bosfs_mount(struct bosfs *v, bos_u64 nsectors);    /* nsectors = tamano de la particion (0 = no se sabe): crece solo */
int  bosfs_lookup(struct bosfs *v, const char *path, bos_u32 *ino, struct bosfs_inode *in);
int  bosfs_list(struct bosfs *v, bos_u32 dino, bosfs_dir_cb cb, void *ctx);
long long bosfs_read(struct bosfs *v, const struct bosfs_inode *in, bos_u64 off, void *buf, bos_u64 n);
int  bosfs_write(struct bosfs *v, const char *path, const void *data, bos_u64 size);   /* conserva los atributos */
int  bosfs_mkdir(struct bosfs *v, const char *path);
int  bosfs_remove(struct bosfs *v, const char *path);
int  bosfs_rename(struct bosfs *v, const char *from, const char *to);
/* atributos: get -> largo del valor (copia hasta max) o error; set con vlen < 0 lo quita */
int  bosfs_attr_get(struct bosfs *v, const char *path, const char *name, int *type, void *val, int max);
int  bosfs_attr_set(struct bosfs *v, const char *path, const char *name, int type, const void *val, int vlen);
int  bosfs_attr_list(struct bosfs *v, const char *path, bosfs_attr_cb cb, void *ctx);
/* recorre el disco: "NOMBRE" (lo tiene) o "NOMBRE=VALOR" (sin distinguir mayusculas; * = lo que sea) */
int  bosfs_find(struct bosfs *v, const char *query, bosfs_find_cb cb, void *ctx);
bos_u64 bosfs_data_blocks(const struct bosfs *v);       /* bloques para datos en total (sin metadatos) */
const char *bosfs_strerror(int e);
#ifdef BFS_HOST
int  bosfs_check(struct bosfs *v, char *msg, int max);  /* fsck completo (pide memoria: solo en Linux) */
#endif
#endif
