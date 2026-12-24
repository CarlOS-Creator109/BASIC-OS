/* bosfstest.c - prueba de BOSFS en Linux: operaciones al azar contra un modelo en memoria, revision completa y apagones.
 * El apagon es mas malo que el de bfstest: el disco puede REORDENAR lo que no se le pidio asegurar (flush), asi que de lo
 * escrito desde el ultimo flush se pierde una parte al azar, por sectores. Tambien crece la particion, con apagones.
 *   make bosfs-test      o      tools/bosfstest SEMILLA [PASOS]                                    GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bosfs.h"

#define MAXMB 640
#define NF 60
static unsigned char *disk, *dur;                /* lo que se lee / lo que seguro quedo en el plato */
static struct pend { bos_u64 lba; bos_u32 n; unsigned char *d; } *pend;
static int np, cap, crashed, last_op, seed, step;
static long budget = -1;
static bos_u64 part = 64 * 2048;
static struct bosfs v;

static void fail(const char *a) { printf("FALLO (semilla %d, paso %d, op %d): %s\n", seed, step, last_op, a); exit(1); }
static int m_rd(void *c, bos_u64 l, bos_u32 n, void *b)
{
    (void)c;
    if (l + n > part) return 1;
    memcpy(b, disk + l * 512, (size_t)n * 512);
    return 0;
}
static int m_wr(void *c, bos_u64 l, bos_u32 n, const void *b)
{
    (void)c;
    if (l + n > part) fail("escribe fuera de la particion");
    if (!budget) { crashed = 1; return 1; }
    if (budget > 0) budget--;
    memcpy(disk + l * 512, b, (size_t)n * 512);
    if (np == cap) pend = realloc(pend, (size_t)(cap = cap ? cap * 2 : 256) * sizeof *pend);
    pend[np].lba = l; pend[np].n = n;
    pend[np].d = malloc((size_t)n * 512);
    memcpy(pend[np++].d, b, (size_t)n * 512);
    return 0;
}
static void asentar(int todo)                    /* todo = 0: solo una parte, por sectores */
{
    int i, modo = rand() % 3;
    bos_u32 k;
    for (i = 0; i < np; i++) {
        int pasa = modo == 0 ? rand() % 2 : modo == 1 ? rand() % 10 != 0 : rand() % 10 == 0;
        for (k = 0; k < pend[i].n; k++)
            if (todo || (rand() % 50 ? pasa : !pasa)) memcpy(dur + (pend[i].lba + k) * 512, pend[i].d + k * 512, 512);
        if (!todo) memcpy(disk + pend[i].lba * 512, dur + pend[i].lba * 512, (size_t)pend[i].n * 512);
        free(pend[i].d);
    }
    np = 0;
}
static int m_fl(void *c)
{
    (void)c;
    if (!budget) { crashed = 1; return 1; }
    asentar(1);
    return 0;
}

struct mf { char name[80]; unsigned char *data; size_t size; int live; char at[6][3000]; };
static struct mf model[NF];
static const char *const an[6] = { "ARTISTA", "Titulo", "NOTA", "VERSION", "X", "largo" };

static int coincide(struct mf *m)                /* el disco tiene justo esto? */
{
    struct bosfs_inode in;
    unsigned char *b;
    int r = bosfs_lookup(&v, m->name, 0, &in), k;
    if (!m->live) return r == BOSFS_ENOENT;
    if (r || in.size != m->size) return 0;
    b = malloc(m->size + 1);
    r = bosfs_read(&v, &in, 0, b, m->size) == (long long)m->size && !memcmp(b, m->data, m->size);
    if (r && m->size > 9000) {                   /* un pedazo cualquiera */
        size_t o = (size_t)rand() % m->size, n = (size_t)rand() % (m->size - o);
        r = bosfs_read(&v, &in, o, b, n) == (long long)n && !memcmp(b, m->data + o, n);
    }
    free(b);
    for (k = 0; r && k < 6; k++) {
        char t[3001];
        int n = bosfs_attr_get(&v, m->name, an[k], 0, t, 3000);
        if (!m->at[k][0]) r = n == BOSFS_ENOATTR;
        else r = n == (int)strlen(m->at[k]) && !memcmp(t, m->at[k], (size_t)n);
    }
    return r;
}
static void verify(void)
{
    static char msg[2000];
    int i;
    if (bosfs_check(&v, msg, sizeof msg)) fail(msg);
    for (i = 0; i < NF; i++) if (!coincide(&model[i])) fail(model[i].name);
}
static int cuenta(void *c, const char *p) { (void)p; ++*(int *)c; return 0; }

/* el lector del kernel de 32 bits (bosfs.c con BOSFS_RO): con el diario a medias tiene que ver lo mismo que quede despues
 * de repetirlo, y sin escribir nada */
int ro_mount(struct bosfs *v, bos_u64 n);
int ro_lookup(struct bosfs *v, const char *p, bos_u32 *ino, struct bosfs_inode *in);
int ro_list(struct bosfs *v, bos_u32 d, bosfs_dir_cb cb, void *ctx);
long long ro_read(struct bosfs *v, const struct bosfs_inode *in, bos_u64 off, void *buf, bos_u64 n);
static struct bosfs w;
static int diarios;
static int ro_wr(void *c, bos_u64 l, bos_u32 n, const void *b) { (void)c; (void)l; (void)n; (void)b; fail("el lector escribio"); return 1; }
struct arbol { int ro, n; char p[200][300]; bos_u64 h; };
static int arbol_cb(void *ctx, const char *nm, int nl, bos_u32 ino, int type, bos_u64 size)
{
    struct arbol *a = ctx;
    int i;
    if (a->n < 200) snprintf(a->p[a->n++], 300, "%c%.*s", type == BOSFS_T_DIR ? 'D' : 'F', nl, nm);
    for (i = 0; i < nl; i++) a->h = (a->h ^ (unsigned char)nm[i]) * 1099511628211ull;
    a->h = (a->h ^ ino ^ size << 20) * 1099511628211ull;
    return 0;
}
static bos_u64 huella(int ro, const char *dir)
{
    struct arbol *a = calloc(1, sizeof *a);
    struct bosfs_inode in;
    struct bosfs *q = ro ? &w : &v;
    bos_u32 ino;
    bos_u64 h, i;
    int k;
    a->h = 14695981039346656037ull;
    if ((ro ? ro_lookup : bosfs_lookup)(q, dir, &ino, &in) || (ro ? ro_list : bosfs_list)(q, ino, arbol_cb, a)) fail("lector: carpeta");
    h = a->h;
    for (k = 0; k < a->n; k++) {
        char p[700];
        snprintf(p, sizeof p, "%s/%s", dir, a->p[k] + 1);
        if (a->p[k][0] == 'D') { h = h * 31 + huella(ro, p); continue; }
        if ((ro ? ro_lookup : bosfs_lookup)(q, p, 0, &in)) fail("lector: archivo");
        unsigned char *b = malloc(in.size + 1);
        if ((ro ? ro_read : bosfs_read)(q, &in, 0, b, in.size) != (long long)in.size) fail("lector: datos");
        for (i = 0; i < in.size; i++) h = (h ^ b[i]) * 1099511628211ull;
        free(b);
    }
    free(a);
    return h;
}

int main(int argc, char **argv)
{
    int i, k, crashes = 0, ok = 0, creces = 0, pasos = argc > 2 ? atoi(argv[2]) : 4000, r;
    seed = argc > 1 ? atoi(argv[1]) : 1;
    srand((unsigned)seed);
    disk = malloc((size_t)MAXMB << 20); dur = malloc((size_t)MAXMB << 20);
    for (i = 0; i < 64 << 20; i++) disk[i] = dur[i] = (unsigned char)(i * 31 >> 7);     /* un disco usado, no en ceros */
    v.rd = m_rd; v.wr = m_wr; v.flush = m_fl; v.tx = malloc((size_t)BOSFS_TXMAX * BOSFS_BS); v.now = 1798000000;
    if (sizeof(struct bosfs_super) != 256 || sizeof(struct bosfs_group) != 64 || sizeof(struct bosfs_inode) != 512) fail("estructuras");
    if ((r = bosfs_mkfs(&v, part, "PRUEBA")) || (r = bosfs_mount(&v, part))) fail(bosfs_strerror(r));
    if (bosfs_mkdir(&v, "/D") || bosfs_mkdir(&v, "/D/Sub carpeta")) fail("mkdir");
    for (i = 0; i < NF; i++)
        snprintf(model[i].name, sizeof model[i].name, "%s/archivo número %d.dat", i % 3 == 0 ? "" : i % 3 == 1 ? "/D" : "/D/Sub carpeta", i);
    /* partirlo en pedazos: archivos chicos por todo el disco y borrar uno si y uno no -> un archivo de miles de tramos */
    {
        char p[80];
        int n = 0;
        size_t sz;
        unsigned char *g;
        bosfs_mkdir(&v, "/T");
        for (; n < 2040; n++) {                  /* (hay 2048 inodos por grupo) */
            snprintf(p, sizeof p, "/T/%05d", n);
            r = bosfs_write(&v, p, "hola", 4);
            if (r == BOSFS_ENOSPC) break;
            if (r) fail(bosfs_strerror(r));
        }
        for (i = 0; i < n; i += 2) { snprintf(p, sizeof p, "/T/%05d", i); if (bosfs_remove(&v, p)) fail("borrar /T"); }
        sz = (size_t)(v.sb.free_blocks - 40) * 4096;
        g = malloc(sz);
        for (k = 0; k < (int)sz; k++) g[k] = (unsigned char)(k * 7 >> 3);
        if ((r = bosfs_write(&v, "/GRANDE", g, sz))) fail(bosfs_strerror(r));
        {
            struct bosfs_inode in;
            unsigned char *b = malloc(sz);
            if (bosfs_lookup(&v, "/GRANDE", 0, &in) || in.next < 600) fail("se esperaban muchos tramos");
            if (bosfs_read(&v, &in, 0, b, sz) != (long long)sz || memcmp(b, g, sz)) fail("archivo en pedazos");
            free(b);
            printf("  un archivo de %zu MB en %u tramos: bien\n", sz >> 20, in.next);
        }
        free(g);
        verify();
        if (bosfs_write(&v, "/NO CABE", disk, 8 << 20) != BOSFS_ENOSPC) fail("debia decir que no hay espacio");
        verify();
        if (bosfs_remove(&v, "/GRANDE")) fail("borrar /GRANDE");
        if (bosfs_remove(&v, "/T") != BOSFS_ENOTEMPTY) fail("borro una carpeta con cosas");
        for (i = 1; i < n; i += 2) { snprintf(p, sizeof p, "/T/%05d", i); if (bosfs_remove(&v, p)) fail("borrar /T"); }
        if (bosfs_remove(&v, "/T")) fail("borrar /T vacia");
        verify();
    }
    /* crecer con un apagon en CADA escritura, una por una */
    {
        unsigned char *foto = malloc(64 << 20);
        bos_u64 meta = 300 * 2048 + 4096 * 8;
        if (bosfs_write(&v, model[0].name, "crece", 5)) fail("escribir antes de crecer");
        model[0].live = 1; model[0].size = 5; model[0].data = malloc(6); memcpy(model[0].data, "crece", 5);
        asentar(1);
        memcpy(foto, dur, 64 << 20);
        for (k = 0, r = 1; r; k++) {
            part = meta;
            memcpy(dur, foto, 64 << 20);
            memset(dur + (64 << 20), 0xA5, (size_t)(part - 64 * 2048) * 512);
            memcpy(disk, dur, (size_t)part * 512);
            crashed = 0;
            budget = k;
            r = bosfs_mount(&v, part);
            budget = -1;
            r = crashed;
            if (r) asentar(0);
            if (bosfs_mount(&v, part)) fail("crecer con apagon: no monta");
            if (v.sb.nblocks != part / 8) fail("no crecio al montar otra vez");
            verify();
        }
        printf("  crecer de 64 a 316 MB con un apagon en cada una de sus %d escrituras: bien\n", k - 1);
        free(foto);
        part = v.sb.nblocks * 8;
        if (bosfs_remove(&v, model[0].name)) fail("borrar despues de crecer");
        model[0].live = 0;
    }
    for (step = 1; step <= pasos; step++) {
        int f = rand() % NF, op = rand() % 12, crash = rand() % 5 == 0;
        struct mf *m = &model[f];
        static struct mf nuevo;
        nuevo = *m;
        last_op = op;
        if (op == 11 && rand() % 20) op = 0;
        if (op < 5) {                             /* escribir o reemplazar */
            nuevo.size = (size_t)(rand() % 6 == 0 ? rand() % 2500000 : rand() % 20000);
            nuevo.data = malloc(nuevo.size + 1);
            for (i = 0; i < (int)nuevo.size; i++) nuevo.data[i] = (unsigned char)(rand() >> 3 ^ step);
            nuevo.live = 1;
        } else if (op < 7) { nuevo.live = 0; memset(nuevo.at, 0, sizeof nuevo.at); }
        else if (op < 10 && m->live) {            /* atributo: poner, cambiar o quitar */
            int n = rand() % 4 == 0 ? 0 : rand() % 5 == 0 ? 1 + rand() % 900 : 1 + rand() % 40;
            k = rand() % 6;
            for (i = 0; i < n; i++) nuevo.at[k][i] = (char)('A' + rand() % 26);
            nuevo.at[k][n] = 0;
        }
        crashed = 0;
        budget = crash ? rand() % (op == 11 ? 30 : 45) : -1;
        v.now++;
        if (op < 5) r = bosfs_write(&v, m->name, nuevo.data, nuevo.size);
        else if (op < 7) { r = bosfs_remove(&v, m->name); if (!m->live && r == BOSFS_ENOENT) r = 0; }
        else if (op < 10) {
            if (!m->live) r = 0;
            else r = bosfs_attr_set(&v, m->name, an[k], BOSFS_A_TEXT, nuevo.at[k], nuevo.at[k][0] ? (int)strlen(nuevo.at[k]) : -1);
            if (r == BOSFS_ENOATTR && !m->at[k][0]) r = 0;
        } else if (op == 10) {                    /* a otro nombre y de vuelta (dos operaciones) */
            char tmp[80];
            snprintf(tmp, sizeof tmp, "/temporal %d", step);
            r = bosfs_rename(&v, m->name, tmp);
            if (!r) r = bosfs_rename(&v, tmp, m->name);
            if (r == BOSFS_ENOENT && !m->live) r = 0;
            if (crashed) {
                budget = -1;
                asentar(0);
                if (bosfs_mount(&v, part)) fail("no monta");
                bosfs_rename(&v, tmp, m->name);
                crashes++; crashed = 0;
                if (!coincide(m)) fail("renombrar con apagon");
                r = 0;
            }
        } else {                                  /* crecer la particion */
            bos_u64 antes = part, x = part + (bos_u64)(rand() % 60000) * 8;
            if (x > (bos_u64)MAXMB * 2048) x = (bos_u64)MAXMB * 2048;
            part = x;
            memset(disk + antes * 512, 0xA5, (x - antes) * 512);
            memset(dur + antes * 512, 0xA5, (x - antes) * 512);
            r = bosfs_mount(&v, part);
            creces++;
            if (crashed) r = 1;
        }
        budget = -1;
        if (crashed) {                            /* apagon: se pierde una parte de lo que no se aseguro */
            crashes++;
            asentar(0);
            bos_u64 h32;
            if (!w.tx) { w.rd = m_rd; w.wr = ro_wr; w.tx = malloc((size_t)BOSFS_TXMAX * BOSFS_BS); }
            if (ro_mount(&w, part)) fail("el lector no monta");
            diarios += w.ntx != 0;
            h32 = huella(1, "");
            if ((r = bosfs_mount(&v, part))) fail(bosfs_strerror(r));
            if (h32 != huella(0, "")) fail("el lector de 32 bits ve otra cosa");
            if (!coincide(m) && op != 11) {       /* quedo lo viejo o lo nuevo, pero entero */
                if (!coincide(&nuevo)) fail("ni lo viejo ni lo nuevo");
                if (op < 5) { free(m->data); }
                *m = nuevo;
            } else if (op < 5) free(nuevo.data);
            verify();
        } else {
            if (r) fail(bosfs_strerror(r));
            if (op < 5) free(m->data);
            *m = nuevo;
            ok++;
        }
        if (step % 100 == 0) { if ((r = bosfs_mount(&v, part))) fail(bosfs_strerror(r)); verify(); }
    }
    for (i = k = r = 0; i < NF; i++) if (model[i].live && model[i].at[0][0]) k++;
    if (bosfs_find(&v, "artista", cuenta, &r) || r != k) fail("FIND no encontro los mismos");
    /* danos: cada cosa rota se tiene que notar */
    asentar(1);
    disk[100] ^= 1;
    if (bosfs_mount(&v, part) || v.ro != 2) fail("superbloque danado: debia montar la copia, solo para leer");
    if (bosfs_write(&v, "/X", "x", 1) != BOSFS_EROFS) fail("escribio con el superbloque danado");
    disk[100] ^= 1;
    if (bosfs_mount(&v, part)) fail("remontar");
    disk[2 * 4096 + 200] ^= 4;                    /* mapa de bloques del grupo 0 */
    v.hint = 0;
    r = bosfs_write(&v, "/X", "x", 1);
    if (r != BOSFS_ECORR) fail("no noto el mapa danado");
    disk[2 * 4096 + 200] ^= 4;
    disk[4 * 4096 + 512 + 20] ^= 1;               /* el inodo de la raiz */
    if (bosfs_lookup(&v, "/D", 0, 0) != BOSFS_ECORR) fail("no noto el inodo danado");
    disk[4 * 4096 + 512 + 20] ^= 1;
    { bos_u64 p = part; if (bosfs_mount(&v, v.sb.nblocks * 8 - 80) || v.ro != 3) fail("particion achicada: solo leer"); part = p; }
    if (bosfs_mount(&v, part)) fail("mount final");
    verify();
    if (!diarios) fail("ningun apagon dejo el diario a medias: el lector quedo sin probar");
    printf("  el lector de 32 bits vio lo mismo en todos los apagones (%d con el diario a medias): bien\n", diarios);
    printf("bosfstest: semilla %d bien: %d operaciones, %d apagones, crecio %d veces (64 -> 316 -> %llu MB, %u grupos)\n", seed, ok, crashes,
           creces, (unsigned long long)(v.sb.nblocks / 256), v.sb.ngroups);
    return 0;
}
