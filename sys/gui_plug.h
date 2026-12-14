/* gui_plug.h - carga FONDOFX.ELF (los fondos animados compilados con -O2 y SSE2) y los dibuja por franjas en todos
 * los nucleos. Si no hay ELF (32 bits, o falta el archivo) se usa la copia integrada de gui_fx.h. Se incluye desde
 * gui.c despues de gui_fx.h.
 *
 * El cargador es el del kernel (elfmod.c) en chiquito: PIE con solo reubicaciones R_X86_64_RELATIVE, en un banco
 * de RAM propio ("FONDOFX") que se suelta al cerrar el escritorio. */

static const struct fx_plug *fxp = &fx_builtin;
static int fx_ncpu = 1;
static unsigned long long fx_bank;
static int fx_from_elf;

#ifdef __x86_64__
struct fe_ehdr { u8 id[16]; unsigned short type, machine; u32 version; unsigned long long entry, phoff, shoff; u32 flags;
                 unsigned short ehsize, phentsize, phnum, shentsize, shnum, shstrndx; };
struct fe_phdr { u32 type, flags; unsigned long long offset, vaddr, paddr, filesz, memsz, align; };
struct fe_dyn { unsigned long long tag, val; };
struct fe_rela { unsigned long long offset, info, addend; };

static const struct fx_plug *fx_elf_load(const char *name, const struct fx_host *h)
{
    unsigned long long bsz = K->ram(RAM_INFO, 0, 2, 0), lo = ~0ull, hi = 0, bias;
    unsigned total = 0;
    int len, i;
    u8 *f, *dst;
    const struct fe_ehdr *e;
    const struct fx_plug *(*entry)(const struct fx_host *);
    if (!bsz || !(fx_bank = K->ram(RAM_ALLOC, 0, 1, "FONDOFX")))
        return 0;
    /* el archivo arriba del banco, la imagen cargada abajo */
    f = (u8 *)(unsigned long)(fx_bank + bsz / 2);
    dst = (u8 *)(unsigned long)fx_bank;
    len = K->read(name, (char *)f, (int)(bsz / 2), &total);
    e = (const struct fe_ehdr *)f;
    if (len < (int)sizeof *e || total > (unsigned)len || e->id[0] != 0x7f || e->id[1] != 'E' || e->id[4] != 2 ||
        e->machine != 62 || e->type != 3 || e->phoff + (unsigned long long)e->phnum * e->phentsize > (unsigned)len)
        goto mal;
    for (i = 0; i < e->phnum; i++) {
        const struct fe_phdr *p = (const struct fe_phdr *)(f + e->phoff + (unsigned long long)i * e->phentsize);
        if (p->type != 1) continue;
        if (p->vaddr < lo) lo = p->vaddr;
        if (p->vaddr + p->memsz > hi) hi = p->vaddr + p->memsz;
    }
    if (lo == ~0ull || hi - lo > bsz / 2)
        goto mal;
    bias = (unsigned long long)(unsigned long)dst - lo;
    for (i = 0; i < e->phnum; i++) {
        const struct fe_phdr *p = (const struct fe_phdr *)(f + e->phoff + (unsigned long long)i * e->phentsize);
        if (p->type != 1) continue;
        if (p->offset + p->filesz > (unsigned)len) goto mal;
        memcpy((void *)(unsigned long)(p->vaddr + bias), f + p->offset, (unsigned)p->filesz);
        if (p->memsz > p->filesz)
            memset((void *)(unsigned long)(p->vaddr + bias + p->filesz), 0, (unsigned)(p->memsz - p->filesz));
    }
    for (i = 0; i < e->phnum; i++) {
        const struct fe_phdr *p = (const struct fe_phdr *)(f + e->phoff + (unsigned long long)i * e->phentsize);
        const struct fe_dyn *d;
        unsigned long long rela = 0, relasz = 0, relaent = sizeof(struct fe_rela), off;
        if (p->type != 2) continue;
        for (d = (const struct fe_dyn *)(f + p->offset); (const u8 *)d < f + p->offset + p->filesz && d->tag; d++) {
            if (d->tag == 7) rela = d->val;
            else if (d->tag == 8) relasz = d->val;
            else if (d->tag == 9) relaent = d->val;
        }
        for (off = 0; off < relasz; off += relaent) {
            const struct fe_rela *r = (const struct fe_rela *)(unsigned long)(rela + bias + off);
            if ((r->info & 0xffffffffu) != 8)
                goto mal;                        /* solo R_X86_64_RELATIVE */
            *(unsigned long long *)(unsigned long)(r->offset + bias) = r->addend + bias;
        }
    }
    entry = (const struct fx_plug *(*)(const struct fx_host *))(unsigned long)(e->entry + bias);
    {
        const struct fx_plug *pl = entry(h);
        if (pl && pl->ver == FX_PLUG_VER && pl->frame && pl->band && pl->dirty)
            return pl;
    }
mal:
    K->ram(RAM_FREE, fx_bank, 0, "FONDOFX");
    fx_bank = 0;
    return 0;
}
#endif

static void fx_setup(void)
{
    if (K->ver >= 21 && K->cpu)
        fx_ncpu = (int)K->cpu(CPU_COUNT, 0, 0, 0);
#ifdef __x86_64__
    {
        static struct fx_host h;
        const struct fx_plug *pl;
        h.ver = FX_PLUG_VER;
        h.K = K;
        h.desk = desk;
        h.sw = SW;
        h.sh = SH;
        h.icons = icons;
        h.nicons = NITEMS;
        pl = fx_elf_load("SYS:FONDOFX.ELF", &h);
        if (pl) {
            fxp = pl;
            fx_from_elf = 1;
        }
    }
#endif
    fxp->init();
    if (fxp != &fx_builtin)
        fx_builtin.init();                       /* la integrada tambien (la usa el arranque si el ELF falla) */
}

static void fx_close(void)
{
    if (fx_bank)
        K->ram(RAM_FREE, fx_bank, 0, "FONDOFX");
    fx_bank = 0;
    fxp = &fx_builtin;
}

/* pintar el recorte actual (cl_*) del fondo m, repartido en franjas entre los nucleos */
struct fx_job { int m, x0, y0, x1, y1, nb; };
static void fx_band_job(void *a, int i)
{
    const struct fx_job *j = a;
    int h = j->y1 - j->y0, ya = j->y0 + h * i / j->nb, yb = j->y0 + h * (i + 1) / j->nb;
    if (yb > ya)
        fxp->band(j->m, j->x0, ya, j->x1, yb);
}

static void fx_draw(int m)
{
    struct fx_job j;
    j.m = m; j.x0 = cl_x0; j.y0 = cl_y0; j.x1 = cl_x1; j.y1 = cl_y1;
    j.nb = fx_ncpu > 1 ? fx_ncpu * 3 : 1;        /* mas franjas que nucleos: si uno tarda, los otros siguen */
    if (j.nb > (j.y1 - j.y0) / 8)
        j.nb = (j.y1 - j.y0) / 8;
    if (j.nb < 1)
        j.nb = 1;
    if (j.nb > 1 && K->ver >= 21 && K->cpu)
        K->cpu(CPU_RUN, fx_band_job, &j, j.nb);
    else {
        int i;
        for (i = 0; i < j.nb; i++)
            fx_band_job(&j, i);
    }
}
