/* user.c - RING 3: programas de usuario con su propio espacio de direcciones (el primer paso para ser Unix-like)
 *
 * Hasta ahora todo corria en ring 0 con identidad total: un programa mal hecho tumbaba el sistema. Ahora un
 * programa ELF64 (ver tools/bos-user y ulibc/) corre en ring 3:
 *   - cada proceso tiene su propia PML4. La primera entrada (los primeros 512 GB: kernel, RAM, framebuffer) se
 *     comparte y es SOLO de supervisor; el programa vive en la segunda (0x80_0000_0000 en adelante), que solo
 *     existe en su espacio. Si toca memoria del kernel o de otro lado: fallo de pagina -> el proceso muere con
 *     "fallo de segmentacion" y el sistema sigue.
 *   - llega al kernel con la instruccion SYSCALL y los numeros y registros de Linux x86-64 (rax = numero,
 *     rdi rsi rdx r10 r8 r9 = argumentos, resultado en rax, -errno si falla). Asi mas adelante pueden correr
 *     binarios estaticos de Linux casi tal cual.
 *   - memoria: un banco de 32 MB por proceso (pila del kernel de 128 KB, tablas de pagina y paginas del programa
 *     salen de ahi; el archivo ELF se lee al final del banco). Al terminar el banco se devuelve entero.
 *   - NPA (Numero de Proceso Activo = el PID): NPA 1 KERNEL, 2 BASIC, 3 ESCRITORIO; los programas empiezan en el 4.
 *
 * Por ahora: UN proceso de ring 3 a la vez, lanzado de forma bloqueante desde la consola (RUN3 "HD0.1:/BIN/X.ELF").
 * ESC lo mata (la tecla se revisa desde el reloj). Falta: fork/exec/wait y planificador de procesos (siguiente paso).
 */
#include "kernel.h"
#include "fs.h"
#include "kapi.h"

#ifdef __x86_64__

#define UBASE     0x8000000000ull               /* segunda entrada de la PML4 */
#define UTOP      0x10000000000ull
#define UEXE      0x8000400000ull               /* donde cae un ELF PIE */
#define UMMAP     0x8040000000ull
#define USTACK    0x8080000000ull               /* tope de la pila */
#define USTK_SZ   0x40000u                      /* 256 KB */
#define BANK      0x2000000ull
#define KSTK      0x20000u                      /* pila del kernel de cada proceso */
#define STAGE_OFF 0x1800000ull                  /* el ELF se lee en bank+24 MB (max 8 MB) */
#define STAGE_MAX 0x800000u
#define MAXP      8
#define NFD       16

struct proc {
    int npa, state, code;                       /* state: 0 libre, 1 corriendo, 2 termino */
    char name[12];
    u64 bank, off, lim, cr3, brk, mmap;
    int fd[NFD];                                /* descriptor del kernel + 1 (0 = libre) */
    char lb[256];
    int lbn, lbp;
};

static struct proc P[MAXP];
static struct proc *cur, *uctx;
static int next_npa = 4;
u64 kcr3, kctx_rsp, ksp_top, usr_rsp;
static int sys_ready;

void irq_set_rsp0(u64 v);

/* ---- entrada y salida de ring 3 ---- */
__asm__(
    ".text\n"
    /* user_go(cr3, rip, rsp, ksp): guarda el contexto del que llama, cambia de PML4 y entra a ring 3 con iretq */
    ".globl user_go\nuser_go:\n"
    " pushfq\n push %rbp\n push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
    " mov %rsp, kctx_rsp(%rip)\n mov %rcx, ksp_top(%rip)\n mov %rdi, %cr3\n"
    " push $0x1B\n push %rdx\n push $0x202\n push $0x23\n push %rsi\n"
    " xor %eax,%eax\n xor %ebx,%ebx\n xor %ecx,%ecx\n xor %edx,%edx\n xor %esi,%esi\n xor %edi,%edi\n xor %ebp,%ebp\n"
    " xor %r8d,%r8d\n xor %r9d,%r9d\n xor %r10d,%r10d\n xor %r11d,%r11d\n xor %r12d,%r12d\n xor %r13d,%r13d\n"
    " xor %r14d,%r14d\n xor %r15d,%r15d\n iretq\n"
    /* user_back(status): vuelve (desde un syscall, una excepcion o el reloj) al que llamo a user_go */
    ".globl user_back\nuser_back:\n"
    " cli\n mov kcr3(%rip), %rax\n mov %rax, %cr3\n mov kctx_rsp(%rip), %rsp\n mov %rdi, %rax\n"
    " pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbx\n pop %rbp\n popfq\n ret\n"
    /* SYSCALL: pila del kernel del proceso, registros a una struct sregs y a C */
    ".globl syscall_entry\nsyscall_entry:\n"
    " mov %rsp, usr_rsp(%rip)\n mov ksp_top(%rip), %rsp\n"
    " pushq usr_rsp(%rip)\n push %r11\n push %rcx\n push %rax\n push %rdi\n push %rsi\n push %rdx\n push %r10\n"
    " push %r8\n push %r9\n push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n"
    " mov %rsp, %rdi\n cld\n call sys_handler\n cli\n"
    " pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n pop %r9\n pop %r8\n pop %r10\n pop %rdx\n"
    " pop %rsi\n pop %rdi\n pop %rax\n pop %rcx\n pop %r11\n pop %rsp\n sysretq\n");

u64 user_go(u64 cr3, u64 rip, u64 rsp, u64 ksp);
void user_back(u64 status) __attribute__((noreturn));
extern void syscall_entry(void);

static void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static u64 rdmsr(u32 m) { u32 lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return ((u64)hi << 32) | lo; }

static void sys_setup(void)
{
    if (sys_ready) return;
    wrmsr(0xC0000080, rdmsr(0xC0000080) | 1);                       /* EFER.SCE */
    wrmsr(0xC0000081, (0x10ull << 48) | (0x08ull << 32));           /* STAR: sysret CS=0x23 SS=0x1B; syscall CS=0x08 */
    wrmsr(0xC0000082, (u64)(unsigned long)syscall_entry);           /* LSTAR */
    wrmsr(0xC0000084, 0x700);                                       /* SFMASK: sin IF, DF ni TF */
    sys_ready = 1;
}

/* ---- memoria del proceso ---- */
static u64 frame(struct proc *p)
{
    u64 a;
    if (p->off + 4096 > p->lim) return 0;
    a = p->bank + p->off;
    p->off += 4096;
    memset((void *)(unsigned long)a, 0, 4096);
    return a;
}

static u64 *pte(struct proc *p, u64 va, int create)
{
    u64 *t = (u64 *)(unsigned long)p->cr3;
    int sh;
    for (sh = 39; sh > 12; sh -= 9) {
        u64 *e = &t[(va >> sh) & 511];
        if (!(*e & 1)) {
            u64 f;
            if (!create || !(f = frame(p))) return 0;
            *e = f | 7;
        }
        t = (u64 *)(unsigned long)(*e & 0x000FFFFFFFFFF000ull);
    }
    return &t[(va >> 12) & 511];
}

static int mappage(struct proc *p, u64 va, int rw)
{
    u64 *e = pte(p, va, 1);
    if (!e) return -1;
    if (!*e) {
        u64 f = frame(p);
        if (!f) return -1;
        *e = f | (rw ? 7 : 5);
    } else if (rw)
        *e |= 2;
    return 0;
}

static int uok(u64 va, u64 n, int w)                /* [va, va+n) es del proceso y esta mapeado? */
{
    u64 a, need = w ? 7 : 5;
    if (va < UBASE || va + n < va || va + n > UTOP) return 0;
    for (a = va & ~0xFFFull; a < va + n; a += 4096) {
        u64 *t = pte(uctx, a, 0);
        if (!t || (*t & need) != need) return 0;
    }
    return 1;
}

static int ustr(u64 va, char *out, int max)         /* cadena del usuario -> kernel */
{
    int i;
    for (i = 0; i < max - 1; i++) {
        if (!uok(va + i, 1, 0)) return -1;
        out[i] = *(const char *)(unsigned long)(va + i);
        if (!out[i]) return 0;
    }
    out[i] = 0;
    return 0;
}

/* ---- ELF ---- */
struct eh { u8 id[16]; u16 type, machine; u32 ver; u64 entry, phoff, shoff; u32 flags; u16 ehs, phes, phn, shes, shn, shx; };
struct ph { u32 type, flags; u64 off, vaddr, paddr, filesz, memsz, align; };

static int load_elf(struct proc *p, const u8 *f, unsigned len, u64 *entry)
{
    const struct eh *e = (const struct eh *)f;
    u64 min = ~0ull, bias, end = 0;
    int i;
    if (len < sizeof *e || e->id[0] != 0x7F || e->id[1] != 'E' || e->id[2] != 'L' || e->id[3] != 'F' ||
        e->id[4] != 2 || e->machine != 62 || (e->type != 2 && e->type != 3) || e->phoff + (u64)e->phn * e->phes > len)
        return -2;
    for (i = 0; i < e->phn; i++) {
        const struct ph *h = (const struct ph *)(f + e->phoff + (u64)i * e->phes);
        if (h->type == 1 && h->vaddr < min) min = h->vaddr;
    }
    if (min == ~0ull) return -2;
    bias = e->type == 3 ? UEXE - (min & ~0xFFFull) : 0;
    for (i = 0; i < e->phn; i++) {
        const struct ph *h = (const struct ph *)(f + e->phoff + (u64)i * e->phes);
        u64 va = h->vaddr + bias, a;
        if (h->type != 1) continue;
        if (va < UBASE || va + h->memsz < va || va + h->memsz >= UMMAP || h->off + h->filesz > len) return -2;
        for (a = va & ~0xFFFull; a < va + h->memsz; a += 4096)
            if (mappage(p, a, h->flags & 2)) return -3;
        memcpy((void *)(unsigned long)va, f + h->off, (size_t)h->filesz);
        if (va + h->memsz > end) end = va + h->memsz;
    }
    for (i = 0; e->type == 3 && i < e->phn; i++) {          /* reubicaciones R_X86_64_RELATIVE del PIE */
        const struct ph *h = (const struct ph *)(f + e->phoff + (u64)i * e->phes);
        const u64 *d;
        u64 rela = 0, sz = 0, o;
        if (h->type != 2 || h->off + h->filesz > len) continue;
        for (d = (const u64 *)(f + h->off); (const u8 *)d < f + h->off + h->filesz && d[0]; d += 2) {
            if (d[0] == 7) rela = d[1];
            else if (d[0] == 8) sz = d[1];
        }
        for (o = 0; o + 24 <= sz; o += 24) {
            const u64 *r = (const u64 *)(unsigned long)(rela + bias + o);
            if (!uok((u64)(unsigned long)r, 24, 0)) return -2;
            if ((u32)r[1] == 0) continue;
            if ((u32)r[1] != 8 || !uok(r[0] + bias, 8, 0)) return -2;
            *(u64 *)(unsigned long)(r[0] + bias) = bias + r[2];
        }
    }
    if (!e->entry || !uok(e->entry + bias, 1, 0)) return -2;
    *entry = e->entry + bias;
    p->brk = (end + 0xFFF) & ~0xFFFull;
    return 0;
}

/* pila inicial: argc, argv, envp vacio y auxv (AT_PAGESZ), como la deja Linux */
static u64 push_str(u64 sp, const char *s, int l)
{
    sp -= (u64)l + 1;
    memcpy((void *)(unsigned long)sp, s, (size_t)l + 1);
    return sp;
}

static u64 build_stack(struct proc *p, const char *prog, const char *args)
{
    u64 sp = USTACK, a, ptr[17], *w;
    char tmp[100];
    const char *q = args ? args : "";
    int n = 0, i, l;
    for (a = USTACK - USTK_SZ; a < USTACK; a += 4096)
        if (mappage(p, a, 1)) return 0;
    l = (int)strlen(prog);
    sp = push_str(sp, prog, l);                                 /* argv[0] = nombre del programa */
    ptr[n++] = sp;
    while (n < 16) {                                            /* los demas, separados por espacios ("" agrupa) */
        int quo = 0;
        while (*q == ' ') q++;
        if (!*q) break;
        for (l = 0; *q && (quo || *q != ' ') && l < 99; q++) {
            if (*q == '"' || *q == '\'') quo ^= 1;          /* "..." o '...' agrupan (en BASIC no se puede escapar ") */
            else tmp[l++] = *q;
        }
        tmp[l] = 0;
        sp = push_str(sp, tmp, l);
        ptr[n++] = sp;
    }
    sp -= (u64)(n + 7) * 8;
    sp &= ~15ull;
    w = (u64 *)(unsigned long)sp;
    for (i = 0; i < n + 7; i++) w[i] = 0;
    w[0] = (u64)n;
    for (i = 0; i < n; i++) w[1 + i] = ptr[i];
    w[n + 3] = 6;                                               /* AT_PAGESZ */
    w[n + 4] = 4096;
    return sp;
}

/* ---- NPA ---- */
static struct proc *new_proc(void)
{
    int i, best = -1;
    for (i = 0; i < MAXP; i++) {
        if (!P[i].state) { best = i; break; }
        if (P[i].state == 2 && (best < 0 || P[i].npa < P[best].npa)) best = i;     /* la mas vieja ya terminada */
    }
    if (best < 0) return 0;
    memset(&P[best], 0, sizeof P[best]);
    return &P[best];
}

static char *itoa_(char *o, long v)
{
    char t[24];
    int n = 0;
    if (v < 0) { *o++ = '-'; v = -v; }
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *o++ = t[--n];
    return o;
}
static char *cat_(char *o, const char *s) { while (*s) *o++ = *s++; return o; }

/* linea i del comando NPA (0 = no hay mas) */
int npa_line(int i, char *out)
{
    static const char *const fixed[3] = { "KERNEL", "BASIC", "ESCRITORIO" };
    char *o = out;
    int k, n = 0;
    if (i < 3) {
        o = itoa_(o, i + 1);
        o = cat_(o, "  ");
        o = cat_(o, fixed[i]);
        for (k = (int)strlen(fixed[i]); k < 12; k++) *o++ = ' ';
        o = cat_(o, i == 2 && !vga_gui_active() ? "APAGADO" : "VIVO");
        *o = 0;
        return 1;
    }
    for (k = 0; k < MAXP; k++) {
        struct proc *p = &P[k];
        int j;
        if (!p->state || n++ != i - 3) continue;
        o = itoa_(o, p->npa);
        o = cat_(o, "  ");
        o = cat_(o, p->name);
        for (j = (int)strlen(p->name); j < 12; j++) *o++ = ' ';
        if (p->state == 1) o = cat_(o, "CORRIENDO  RING 3");
        else { o = cat_(o, "TERMINO  CODIGO "); o = itoa_(o, p->code); }
        *o = 0;
        return 1;
    }
    return 0;
}

/* ---- llamadas al sistema (numeros de Linux x86-64) ---- */
struct sregs { u64 r15, r14, r13, r12, rbp, rbx, r9, r8, r10, rdx, rsi, rdi, rax, rcx, r11, rsp; };

#define E_NOENT  2
#define E_BADF   9
#define E_NOMEM  12
#define E_FAULT  14
#define E_INVAL  22
#define E_MFILE  24
#define E_NOTTY  25
#define E_NOSYS  38

static long do_write(int fd, u64 buf, u64 n)
{
    u64 i;
    if (!uok(buf, n, 0)) return -E_FAULT;
    if (fd == 1 || fd == 2) {
        for (i = 0; i < n; i++) vga_putc(((const char *)(unsigned long)buf)[i]);
        return (long)n;
    }
    if (fd < 3 || fd >= NFD || !cur->fd[fd]) return -E_BADF;
    i = (u64)fd_write(cur->fd[fd] - 1, (const void *)(unsigned long)buf, (int)n);
    return (long)i;
}

static long do_read(int fd, u64 buf, u64 n)
{
    if (!uok(buf, n, 1)) return -E_FAULT;
    if (fd == 0) {                              /* consola: por lineas, como una terminal normal */
        u64 got = 0;
        if (cur->lbp >= cur->lbn) {
            cur->lbn = kbd_readline(cur->lb, 255);
            cur->lb[cur->lbn++] = '\n';
            cur->lbp = 0;
        }
        while (got < n && cur->lbp < cur->lbn) ((char *)(unsigned long)buf)[got++] = cur->lb[cur->lbp++];
        return (long)got;
    }
    if (fd < 3 || fd >= NFD || !cur->fd[fd]) return -E_BADF;
    return fd_read(cur->fd[fd] - 1, (void *)(unsigned long)buf, (int)n);
}

static long do_open(u64 path, int flags)
{
    char sp[80];
    int fd, kfd, mode = flags & 3;
    if (ustr(path, sp, sizeof sp)) return -E_FAULT;
    if (mode && (flags & 0x40)) mode = (flags & 0x400) ? (O_WR | O_APP) : (mode | O_NEW);
    for (fd = 3; fd < NFD && cur->fd[fd]; fd++) ;
    if (fd >= NFD) return -E_MFILE;
    kfd = fd_open(sp, mode);
    if (kfd < 0) return kfd == FDERR_MANY ? -E_MFILE : kfd == FDERR_NOMEM ? -E_NOMEM : -E_NOENT;
    cur->fd[fd] = kfd + 1;
    return fd;
}

static void close_all(struct proc *p)
{
    int i;
    for (i = 3; i < NFD; i++)
        if (p->fd[i]) { fd_close(p->fd[i] - 1); p->fd[i] = 0; }
}

long sys_handler(struct sregs *r)
{
    long res = -E_NOSYS;
    u64 a = r->rdi, b = r->rsi, c = r->rdx;
    __asm__ volatile("sti");
    switch (r->rax) {
    case 0: res = do_read((int)a, b, c); break;
    case 1: res = do_write((int)a, b, c); break;
    case 2: res = do_open(a, (int)b); break;
    case 3:
        if (a >= 3 && a < NFD && cur->fd[a]) { res = fd_close(cur->fd[a] - 1) < 0 ? -E_BADF : 0; cur->fd[a] = 0; }
        else res = a < 3 ? 0 : -E_BADF;
        break;
    case 8:
        if (a >= 3 && a < NFD && cur->fd[a]) res = fd_seek(cur->fd[a] - 1, (int)b, (int)c);
        else res = -E_BADF;
        break;
    case 9: {                                   /* mmap: solo anonimo */
        u64 len = (b + 0xFFF) & ~0xFFFull, v, m;
        if (!(r->r10 & 0x20) || !len || len > 0x1000000) { res = -E_INVAL; break; }
        v = cur->mmap;
        for (m = 0; m < len; m += 4096)
            if (mappage(cur, v + m, 1)) { res = -E_NOMEM; break; }
        if (m >= len) { cur->mmap += len; res = (long)v; }
        break;
    }
    case 11: res = 0; break;                    /* munmap: la memoria vuelve al terminar el proceso */
    case 12: {                                  /* brk */
        u64 want = a, m;
        res = (long)cur->brk;
        if (want > cur->brk && want < UMMAP) {
            for (m = cur->brk; m < want; m += 4096)
                if (mappage(cur, m, 1)) { want = 0; break; }
            if (want) { cur->brk = (want + 0xFFF) & ~0xFFFull; res = (long)want; }
        }
        break;
    }
    case 13: case 14: res = 0; break;           /* rt_sigaction / rt_sigprocmask: sin senales todavia */
    case 16: res = -E_NOTTY; break;
    case 20: {                                  /* writev */
        u64 i; long t = 0;
        if (!uok(b, c * 16, 0)) { res = -E_FAULT; break; }
        for (i = 0; i < c; i++) {
            const u64 *v = (const u64 *)(unsigned long)(b + i * 16);
            long w = do_write((int)a, v[0], v[1]);
            if (w < 0) { t = w; break; }
            t += w;
        }
        res = t;
        break;
    }
    case 35: {                                  /* nanosleep */
        u64 t0 = irq_ticks, ms;
        if (!uok(a, 16, 0)) { res = -E_FAULT; break; }
        ms = ((const u64 *)(unsigned long)a)[0] * 1000 + ((const u64 *)(unsigned long)a)[1] / 1000000;
        while (irq_ticks - t0 < ms) cpu_idle();
        res = 0;
        break;
    }
    case 39: case 186: case 218: res = cur->npa; break;     /* getpid / gettid / set_tid_address: el NPA */
    case 110: res = 2; break;                   /* getppid: BASIC (NPA 2) */
    case 102: case 104: case 107: case 108: res = 0; break;
    case 79:                                    /* getcwd */
        if (!uok(a, 2, 1)) { res = -E_FAULT; break; }
        ((char *)(unsigned long)a)[0] = '/'; ((char *)(unsigned long)a)[1] = 0;
        res = 2;
        break;
    case 158:                                   /* arch_prctl(ARCH_SET_FS) */
        if (a == 0x1002) { wrmsr(0xC0000100, b); res = 0; } else res = -E_INVAL;
        break;
    case 228:                                   /* clock_gettime */
        if (!uok(b, 16, 1)) { res = -E_FAULT; break; }
        ((u64 *)(unsigned long)b)[0] = irq_ticks / 1000;
        ((u64 *)(unsigned long)b)[1] = (irq_ticks % 1000) * 1000000;
        res = 0;
        break;
    case 60: case 231:
        close_all(cur);
        user_back((u64)(a & 0xFF));
    }
    r->rax = (u64)res;
    return res;
}

/* ---- fallos y teclado ---- */
static void hex_(char *o, u64 v)
{
    int i;
    for (i = 15; i >= 0; i--) { o[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; }
    o[16] = 0;
}

/* desde irq.c: excepcion en ring 3 (la pila del kernel esta intacta, el proceso muere solo) */
void user_fault(u64 vec, u64 rip, u64 cr2, u64 err)
{
    char b[20], n[24];
    int code = 139;                             /* SIGSEGV */
    char *o = n;
    if (vec == 0 || vec == 16 || vec == 19) code = 136;      /* SIGFPE */
    else if (vec == 6) code = 132;                           /* SIGILL */
    o = cat_(o, "\n[NPA "); o = itoa_(o, cur->npa); o = cat_(o, "] ");
    *o = 0;
    vga_puts(n);
    vga_puts(cur->name);
    vga_puts(code == 139 ? ": FALLO DE SEGMENTACION" : code == 136 ? ": ERROR ARITMETICO" : ": INSTRUCCION INVALIDA");
    vga_puts("  RIP "); hex_(b, rip); vga_puts(b);
    if (vec == 14) { vga_puts("  DIR "); hex_(b, cr2); vga_puts(b); }
    vga_puts("  (EXC "); n[0] = (char)('0' + vec / 10); n[1] = (char)('0' + vec % 10); n[2] = 0; vga_puts(n);
    (void)err;
    vga_puts(")\n");
    close_all(cur);
    user_back((u64)code);
}

/* desde el reloj, si estaba corriendo ring 3: ESC mata al programa (el teclado se revisa aqui porque el
 * proceso no llama a kbd_poll; las demas teclas que lleguen mientras calcula se pierden) */
void user_tick(void)
{
    u8 st, sc;
    if (!cur) return;
    st = inb(0x64);
    if (!(st & 1)) return;
    sc = inb(0x60);
    if (st & 0x20) { mouse_byte(sc); return; }
    if (sc == 0x01) {
        vga_puts("\n[ESC] programa detenido\n");
        close_all(cur);
        user_back(130);
    }
}

/* ---- lanzar ---- */
static void load_cr3(u64 v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }

int user_run(const char *spec, const char *args)
{
    struct proc *p;
    const u8 *img = 0;
    unsigned total = 0, n;
    u64 entry = 0, sp, bank;
    int i, k, r, code;
    char *o, msg[48];
    if (cur) return -4;
    if (vga_gui_active()) return -4;
    p = new_proc();
    if (!p) return -3;
    bank = ram_api(RAM_ALLOC, 0, 1, "NPA");
    if (!bank) return -3;
    p->bank = bank;
    p->off = KSTK;
    p->lim = STAGE_OFF;
    img = (const u8 *)(unsigned long)(bank + STAGE_OFF);
    n = (unsigned)fs_read(spec, (char *)(unsigned long)img, (int)STAGE_MAX, &total);
    if ((int)n < 0 || total > STAGE_MAX) { ram_api(RAM_FREE, bank, 0, 0); return (int)n < 0 ? -1 : -2; }
    p->npa = next_npa++;
    for (i = 0, k = 0; spec[i]; i++) if (spec[i] == '/' || spec[i] == ':') k = i + 1;
    for (i = 0; spec[k + i] && spec[k + i] != '.' && i < 11; i++) p->name[i] = spec[k + i];
    p->name[i] = 0;
    p->mmap = UMMAP;
    uctx = p;
    __asm__ volatile("mov %%cr3, %0" : "=r"(kcr3));
    p->cr3 = frame(p);
    ((u64 *)(unsigned long)p->cr3)[0] = ((const u64 *)(unsigned long)(kcr3 & ~0xFFFull))[0];   /* kernel + RAM: supervisor */
    load_cr3(p->cr3);
    r = load_elf(p, img, n, &entry);
    sp = r ? 0 : build_stack(p, p->name, args);
    if (r || !sp) {
        load_cr3(kcr3);
        ram_api(RAM_FREE, bank, 0, 0);
        p->state = 0;
        return r ? r : -3;
    }
    sys_setup();
    wrmsr(0xC0000100, 0);                       /* FS base limpio */
    irq_set_rsp0(bank + KSTK);
    p->state = 1;
    cur = p;
    code = (int)user_go(p->cr3, entry, sp, bank + KSTK);
    cur = 0;                                    /* de vuelta en el kernel */
    p->state = 2;
    p->code = code;
    ram_api(RAM_FREE, bank, 0, 0);
    if (code) {
        o = cat_(msg, "[NPA "); o = itoa_(o, p->npa); o = cat_(o, "] "); o = cat_(o, p->name);
        o = cat_(o, " termino con codigo "); o = itoa_(o, code); o = cat_(o, "\n"); *o = 0;
        vga_puts(msg);
    }
    return 0;
}

#else   /* 32 bits: sin ring 3 */
int user_run(const char *spec, const char *args) { (void)spec; (void)args; return -5; }
int npa_line(int i, char *out)
{
    static const char *const f[3] = { "1  KERNEL", "2  BASIC", "3  ESCRITORIO" };
    int k = 0;
    if (i > 2) return 0;
    while (f[i][k]) { out[k] = f[i][k]; k++; }
    out[k] = 0;
    return 1;
}
#endif
