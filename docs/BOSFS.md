# BOSFS: la mejora de BFS

**El sistema de archivos por defecto desde la 0008.** Es la mejora de BFS. El código está en `bosfs.c` y `bosfs.h`. Falta probarlo en la
Vaio y la Dell. BOSFS (apodo: BoFS) toma el BFS de BASIC-OS y le suma atributos al estilo del
BFS de BeOS/Haiku y grupos al estilo de XFS. El nombre cambia porque el de BeOS también se llama BFS.

En código, comandos y firmas se usa siempre **BOSFS**; "BoFS" solo para platicar.

## Cómo se usa

```
INSTALL                                     opción 1 (Enter): BOSFS; opción 2: el BFS de antes
make super                                  la imagen super, con BOSFS
make super DISK_FS=bfs                      la misma con el BFS de antes
make bosfs-test                             operaciones al azar + apagones, también con el lector de 32 bits
tools/mkbfs nuevo DISCO.img 512             BOSFS (--bfs: el de antes). mkbfs sirve para los dos formatos y reconoce cuál es
tools/mkbfs attr | buscar | crecer          solo BOSFS
```

El kernel de 32 bits solo lo lee (`BOSFS_RO` en `bosfs.c`): guardar da `?READ ONLY DISK`. Si quedó una operación a medias
en el diario, la aplica en memoria y no toca el disco.

## Compatibilidad

| Disco | 0008, 64 bits | 0008, 32 bits | 0007 y anteriores |
|---|---|---|---|
| BFS | lee y escribe | lee y escribe | lee y escribe |
| BOSFS | lee y escribe | lee | no lo reconoce (no lo daña) |

- El kernel y `mkbfs` miran la firma del volumen; no hay que decirles cuál es. **Un disco BFS sigue siendo BFS**: nada lo
  convierte solo, y la 0007 puede volver a usarlo.
- **Pasar un disco BFS a BOSFS sin perder archivos**: arranca la 0008 instalada en ese disco, `INSTALL`, elige ese mismo
  disco y Enter. Lee todo a la RAM y lo vuelve a escribir: haz copia antes, y no lo apagues a la mitad.
- **Versiones futuras de BOSFS**: `feat_compat` (se usa igual), `feat_ro` (una versión vieja solo lo lee) y `feat_incompat`
  (una versión vieja no lo monta). Regla: una versión nueva siempre lee y escribe lo que hicieron las anteriores.

## Lo que ya existía y se conserva

El BFS de hoy (`bfs.c`, `bfs.h`) **no está basado en FAT32**. Ya tiene bloques de 4 KB, inodos, tramos (extents),
nombres de 255 bytes en UTF-8, diario de metadatos, revisión (`bfs_check`) y una prueba con apagones simulados
(`make bfs-test`). Todo eso se queda: BOSFS es la versión 2 del formato, no empezar de cero.

## Lo que le falta a BFS v1

| Problema | Por qué | En BOSFS |
|---|---|---|
| No puede crecer | los mapas y la tabla de inodos miden lo justo para el tamaño original | grupos de 128 MB; crecer = agregar grupos |
| Sin atributos | en el inodo quedan 24 bytes libres | inodo de 512 bytes, 256 para atributos |
| Sin fechas | `now_time()` devuelve siempre 0 | `mtime` y `ctime` reales |
| Sin permisos | no hay campos | `mode`, `uid`, `gid` desde el principio |
| Tope de 267 tramos por archivo | 12 en el inodo + un bloque de 255 | bloques de tramos encadenados |
| No detecta datos dañados | solo el diario lleva suma | CRC32C en superbloque, grupos, mapas, inodos y diario |

## El disco

Bloques de 4 KB. Partición de tipo `0xB0`, la misma de BFS: se distinguen por la firma (`BFS-BOS1` o `BOSFS-02`).

El volumen se divide en grupos de 32,768 bloques (128 MB), porque un bloque de mapa de bits cubre justo eso.
Todos los grupos empiezan igual; `S` es el primer bloque del grupo `g`, o sea `g * 32768`:

```
S+0          superbloque (en el grupo 0) o su copia (en los demás)
S+1          cabecera del grupo
S+2          mapa de bits de bloques
S+3          mapa de bits de inodos
S+4..S+259   tabla de inodos: 2048 de 512 bytes
S+260...     datos y carpetas  (en el grupo 0, primero va el diario: 130 bloques)
```

- El inodo `n` vive en el grupo `n / 2048`, lugar `n % 2048`. El 0 no se usa y el 1 es la raíz.
- El último grupo puede ser más chico, con mínimo 1024 bloques (4 MB). Si sobra menos, no se usa.
- En la imagen de 512 MB salen 4 grupos y 8192 inodos; los metadatos ocupan unos 4.6 MB (menos del 1 %).
- Las copias del superbloque se actualizan al formatear y al crecer, no en cada operación. Si el superbloque se daña, el
  volumen se monta con la copia del grupo 1, **solo para leer**: sirve para sacar los archivos.
- Dar formato es rápido: 4 bloques por grupo. La tabla de inodos no se limpia, manda el mapa.

## Estructuras

```c
struct bosfs_super {            /* 256 bytes */
    char magic[8];              /* "BOSFS-02" */
    u32 version, bsize;
    u64 nblocks;                /* bloques en uso por el volumen */
    u32 group_blocks, ngroups;
    u32 inodes_group, isize;    /* 2048, 512 */
    u64 free_blocks, free_inodes;
    u64 jstart, jblocks, jseq;
    u64 mtime;
    u32 state;                  /* sin usar por ahora */
    u32 feat_compat;            /* desconocidos: se puede montar igual */
    u32 feat_ro;                /* desconocidos: montar solo para leer */
    u32 feat_incompat;          /* desconocidos: no montar */
    u8  uuid[16];
    char label[32];
    u8  spare[100];
    u32 sum;                    /* CRC32C de lo anterior */
};

struct bosfs_group {            /* 64 bytes */
    char magic[4];              /* "BGRP" */
    u32 index, nblocks;
    u32 free_blocks, free_inodes;
    u32 bmap_sum, imap_sum;     /* CRC32C de los dos mapas */
    u8  spare[32];
    u32 sum;
};

struct bosfs_ext { u64 start; u32 len, pad; };          /* 16 bytes */

struct bosfs_inode {            /* 512 bytes */
    u16 type, mode, uid, gid;
    u32 parent, nlink;
    u64 size, mtime, ctime;
    u64 xblock;                 /* más tramos (0 = no hay) */
    u64 ablock;                 /* más atributos (0 = no hay) */
    u32 next, sum;              /* tramos usados; CRC32C con este campo en 0 */
    struct bosfs_ext ext[12];
    u8  attrs[256];
};

struct bosfs_xhead {            /* 16 bytes, y siguen 255 tramos */
    u64 nextblk;                /* el siguiente bloque de tramos */
    u32 n, sum;
};
```

Los campos `feat_*` permiten agregar cosas después sin que un kernel viejo dañe el volumen.

## Atributos

Un atributo es un dato pegado al archivo, aparte de su contenido. Se guardan uno tras otro en `attrs`:

```c
struct bosfs_attr { u8 type, nlen; u16 vlen; };   /* + nombre + valor, alineado a 4; type 0 = fin */
```

Tipos: 1 texto UTF-8, 2 entero con signo de 64 bits, 3 fecha, 4 bytes. BASIC y la kapi solo usan texto. Si no caben en 256
bytes, todos pasan a `ablock`: un bloque con largo, CRC32C y hasta 4088 bytes. Nombre: hasta 63 letras, sin espacios ni `=`.

Al reemplazar un archivo (guardar encima) sus atributos se quedan. `CP`, ARCHIVOS e INSTALL también los copian.

En BASIC:

```
ATTR "CANCION.SID"                         lista los atributos
ATTR "CANCION.SID","ARTISTA","FULANO"      pone uno
ATTR "CANCION.SID","ARTISTA",""            lo quita
FIND "ARTISTA=FULANO"                      busca en todo el disco (`*` = lo que sea; sin valor = que lo tenga)
```

`FIND` recorre el árbol completo: con pocos miles de archivos basta. Los índices (árboles B+, como en BeOS) quedan para
después, detrás de un bit de `feat_ro`: un kernel que no los conozca no debe escribir, porque los dejaría viejos.

Primeros usos: PKG guarda `VERSION`, `AUTOR`, `LICENCIA` y `DESCRIPCION` si la ficha del paquete los trae; `mkbfs meter` pone
`TITULO`, `AUTOR` y `PUBLICADO` a las canciones de SID. Al copiar a BFS o FAT los atributos se pierden, y ARCHIVOS avisa.

## Diario y apagones

Una operación junta en la RAM los bloques de metadatos que cambia (hasta 128) y los guarda así:

1. Los datos del archivo van a bloques nuevos, y las copias de los metadatos al diario. `FLUSH`.
2. La cabecera del diario, con una suma de todo. `FLUSH`. Desde aquí la operación ya pasó.
3. Cada bloque a su lugar. `FLUSH`. Al final el superbloque, que dice cuál fue la última operación. `FLUSH`.

Al montar, si el diario tiene una operación más nueva que el superbloque, se repite. El `FLUSH` solo existe con `DISCO AHCI`;
por la BIOS no hay cómo pedirlo y se depende de que el disco no reordene.

`bosfs-test` simula un disco que sí reordena: en cada apagón pierde una parte al azar de lo escrito desde el último `FLUSH`.

## Crecer

Al montar se compara el tamaño de la partición (del MBR) con `nblocks`.

**Si la partición es más grande**, crece sola:

1. Completa el último grupo si estaba a medias (libera esos bits en su mapa).
2. Escribe los grupos nuevos. Todavía nadie los apunta: si se va la luz, no pasó nada.
3. En una sola operación del diario, cambia el superbloque y el grupo que se completó.
4. Actualiza las copias.

Para que el paso 1 sea seguro, el cambio del mapa va en la misma operación del paso 3.

**Si la partición es más chica** que `nblocks`, se monta solo para leer y se avisa: alguien la achicó sin preparar.

**Encoger** queda para después, y solo sin montar: mover los datos de los grupos que se quitan, renumerar sus inodos
(cambian de grupo, así que hay que corregir las carpetas) y al final achicar la partición.

## Compatibilidad

- El kernel sigue leyendo y escribiendo BFS v1 (`bfs.c` no se toca). Nadie pierde su instalación.
- BOSFS va en archivos nuevos: `bosfs.c` y `bosfs.h`, el mismo código en el kernel y en Linux, como hoy.
- No hay conversión en el sitio. Se pasa copiando: INSTALL a otro disco, o `tools/mkbosfs`.
- **El arranque no cambia**: el kernel y `/SYS` se cargan por sectores fijos, fuera de la partición. No hace falta una
  partición FAT aparte.
- Licencia de los archivos nuevos: GPL-2.0-or-later.

## Pasos

| # | Qué | Estado |
|---|---|---|
| 1 | `bosfs.h`, `bosfs.c`, `tools/mkbfs` | hecho |
| 2 | `bosfs-test`: operaciones al azar + apagones que reordenan | hecho: 12 semillas |
| 3 | Crecer, con un apagón en cada escritura | hecho: de 64 a 316 MB |
| 4 | Montaje en `fs.c`; el sistema corre desde BOSFS | hecho en QEMU |
| 5 | INSTALL y `make super DISK_FS=bosfs` | hecho en QEMU |
| 6 | `ATTR`, `FIND`, kapi 26, PKG | hecho |
| 7 | La Vaio y la Dell | **falta**: con un disco o USB sin datos importantes |
| 8 | Que sea el sistema por defecto | cuando pase el 7 |

## Ideas de dónde vienen

Atributos: BFS de BeOS y Haiku. Grupos: XFS. Sumas en los metadatos: XFS y Btrfs. No se copia código de ninguno; si
algún día se toma algo de Haiku (MIT), se conserva su aviso y se anota en `LICENSES.md`.

Lectura recomendada: *Practical File System Design with the Be File System*, de Dominic Giampaolo.
