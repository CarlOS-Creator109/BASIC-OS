/* user.c - RING 3: procesos de usuario con su propio espacio de direcciones (BASIC-OS se vuelve Unix-like)
 *
 *   - cada proceso tiene su PML4. La primera entrada (los primeros 512 GB: kernel, RAM, framebuffer) se comparte y es
 *     SOLO de supervisor; el programa vive en la segunda (0x80_0000_0000 en adelante). Si toca memoria del kernel o
 *     de otro proceso: fallo de pagina -> muere ese proceso ("fallo de segmentacion") y el sistema sigue.
 *   - llega al kernel con SYSCALL y los numeros/registros de Linux x86-64 (rax = numero, rdi rsi rdx r10 r8 r9).
 *   - memoria: un banco de 32 MB por proceso (pila del kernel de 128 KB, tablas, paginas; el ELF se lee en +24 MB).
 *   - NPA (Numero de Proceso Activo = el PID): 1 KERNEL, 2 BASIC, 3 ESCRITORIO; los programas desde el 4.
 *   - VARIOS procesos a la vez: fork, execve, wait4, kill, nanosleep, sched_yield. El reloj le quita la CPU a un
 *     proceso cada 10 ms (o cuando llega una tecla) y vuelve al bucle del kernel (user_run), que atiende el teclado,
 *     el escritorio y el audio y elige el siguiente proceso listo (turno rotativo).
 *   - las llamadas que esperan (wait4, read de la consola, nanosleep) no se quedan en el kernel: el proceso se marca
 *     como "esperando" con sus registros guardados y la CPU pasa a otro. wait4 se REINICIA (rip - 2) al despertar.
 *
 * RUN3 "HD0.1:/BIN/SH.ELF" corre hasta que terminan todos sus procesos (o ESC, que los mata a todos).
 */
#include "kernel.h"
#include "fs.h"
#include "kapi.h"
#include "module.h"
#include "tools/bn/bnraw.h"

#ifdef __x86_64__

#include "sha256.h"                             /* para pw.h: la clave de sudo (el anillo 3 es solo de 64 bits) */
#include "basic.h"                              /* los plat_* del kernel: los syscalls 405-413 se los prestan a ring 3 */

#define UBASE     0x8000000000ull               /* segunda entrada de la PML4 */
#define UTOP      0x10000000000ull
#define UEXE      0x8000400000ull               /* donde cae un ELF PIE */
#define UMMAP     0x8040000000ull
#define USTACK    0x8080000000ull               /* tope de la pila */
#define USTK_SZ   0x40000u                      /* 256 KB */
#define KSTK      0x20000u                      /* pila del kernel de cada proceso */
#define STAGE_OFF 0x1800000ull                  /* el ELF se lee en bank+24 MB (max 8 MB) */
#define STAGE_MAX 0x800000u
#define MAXP      16
#define NFD       16
#define KFD       8                             /* descriptores del kernel (fd.c) */

enum { P_FREE, P_RUN, P_DONE, P_ZOMBIE, P_WAIT, P_SLEEP, P_READ, P_PIPE };

/* que hay en cada descriptor del proceso: 0 libre, 1..8 archivo de fd.c (+1), la consola, o un extremo de un tubo */
#define F_CONS  0x100
#define F_PR    0x200                           /* | numero de tubo: extremo de lectura */
#define F_PW    0x300                           /* | numero de tubo: extremo de escritura */
#define F_DIR   0x400                           /* | numero: carpeta abierta (getdents64) */
#define NDIRH   8
static struct dirh { int used, pos; char spec[96]; } dirs[NDIRH];
#define NPIPE   24                              /* 8 de antes + los dos de cada socket AF_UNIX conectado */
#define PIPESZ  4096
static struct pipe { int used, rd, wr; unsigned head, cnt; u8 buf[PIPESZ]; } pipes[NPIPE];

/* ---- sockets (socket, bind, listen, accept, connect, socketpair...) ----
 * AF_UNIX / SOCK_STREAM: de verdad, entre procesos de BASIC-OS. Uno conectado son DOS tubos, uno por direccion
 * (pin para leer, pout para escribir), asi que bloquean y despiertan igual que pipe(). Los nombres de bind no crean
 * archivo: viven en esta tabla (un nombre que empieza con 0, el "abstracto" de Linux, se guarda con '@' delante).
 * AF_INET / SOCK_STREAM (0007): una conexion DE VERDAD que se queda abierta (SK_SES): connect() conecta, write()
 * manda al momento, read() devuelve lo que haya llegado (0 = el otro cerro) y poll/select avisan cuando llega algo.
 * Sirve para chats, IRC, telnet, protocolos que van y vienen. BN lleva una sola a la vez (su estado vive en el
 * banco de la tarjeta); si ya hay una abierta, las demas van en el modo de antes, PREGUNTA-RESPUESTA: write()
 * junta la peticion y el primer read() la manda entera y recibe hasta que el servidor cierra (wget, gopher).
 * AF_INET / SOCK_DGRAM: solo DNS. Lo que se manda al puerto 53 se resuelve con BN y la respuesta queda lista
 * para recvfrom: asi getaddrinfo de musl encuentra nombres. AF_INET6 no existe (los programas pasan a IPv4). */
#define F_SOCK  0x500                           /* | numero de socket */
#define NSOCK   16
#define SK_REQ  0x1000000u                      /* peticion TCP: hasta 16 MB; la respuesta va detras (48 MB) */
enum { SK_NEW, SK_LISTEN, SK_CONN, SK_INET, SK_DONE, SK_SES };
static struct usock {
    int used, refs, dom, type, st, nonblock;
    int pin, pout;                              /* AF_UNIX conectado (-1 = ese lado cerrado) */
    char name[64];                              /* AF_UNIX: el de bind (o el del que escucha, en uno aceptado) */
    int q[4], nq;                               /* AF_UNIX escuchando: conexiones sin aceptar */
    u32 ip; u16 port;                           /* AF_INET: destino (orden de red) */
    u64 bank; u32 reqlen, resplen, resppos;     /* AF_INET TCP */
    int err;                                    /* AF_INET TCP: el error de la ida y vuelta (se dice en read) */
    int fin; u64 ult;                           /* SK_SES: el otro cerro / cuando se le pregunto a BN por ultima vez */
    int nd; struct { int len; u8 d[512]; } dq[2];   /* AF_INET UDP: respuestas DNS (musl pregunta A y AAAA juntas) */
} socks[NSOCK];

struct uregs { u64 r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax, rip, cs, rflags, rsp, ss; };

struct proc {
    struct uregs regs;
    u8 fx[512] __attribute__((aligned(16)));
    int npa, ppid, state, code;                 /* code: estado para wait (salida << 8, o la senal) */
    char name[12];
    u64 bank, off, cr3, brk, mmap, fsbase, wake, rbuf, rlen;
    int fd[NFD];                                /* ver F_* */
    char lb[256];
    int lbn, lbp;
    char drv[12], cwd[64];
    char exe[96];                               /* ruta del programa (para /proc/self/exe) */
    int polling;                                /* poll/select esperando hasta pdead */
    int uid;                                    /* 0 = root (despues de sudo), 1000 = bos */
    u64 pdead;                      /* unidad ("HD0.1:") y carpeta actual estilo Unix ("/BIN") */
};

static struct proc P[MAXP];
static struct proc *cur, *uctx;
static int next_npa = 4, running, last;
static int suspended;                    /* hay procesos de anillo 3 vivos, en pausa detras de F2 */
static int vc_leave;                     /* se pidio F1: salir del reparto sin matar a nadie */
static int vc_inline;                    /* 1 = sin cambiar de consola: la salida va donde esta el BASIC.
                                          * Para ordenes cortas (BUSYBOX, SUDO) donde cambiar de pantalla
                                          * y volver haria desaparecer justo lo que querias leer. */

void user_inline(int on) { vc_inline = on; }
static struct proc *root_p;              /* el proceso que lanzo user_run (para el mensaje de salida) */
static int sched_run(void);

/* La superficie de graficos del BASIC de anillo 3 vive en un banco del kernel y se le MAPEA al proceso,
 * que escribe los pixeles ahi sin pasar por el kernel (ver vga.c). Se pide la primera vez que el programa
 * dibuja y se devuelve cuando acaba la sesion de anillo 3. */
static u8 *g3mem;
static u64 g3bank;
static int g3w_, g3h_;

static int gfx3_alloc(void)
{
    unsigned need;
    if (g3mem)
        return 1;
    need = vga_gfx3_bytes();
    if (!need)
        return 0;                               /* sin modo grafico */
    g3bank = ram_api(RAM_ALLOC, 0, (need + 0x1FFFFFFu) / 0x2000000u, "BASIC3");
    if (!g3bank)
        return 0;
    g3mem = (u8 *)(unsigned long)g3bank;
    vga_gfx3_setup(g3mem, &g3w_, &g3h_);
    return 1;
}

static void gfx3_show(void)
{
    if (g3mem)
        vga_gfx3_blit(0, 0, g3w_, g3h_);
}

static void gfx3_done(void)
{
    if (!g3mem)
        return;
    vga_gfx3_setup(0, 0, 0);
    ram_api(RAM_FREE, g3bank, 0, 0);
    g3mem = 0;
    g3bank = 0;
}
static u8 kref[KFD];
u64 kcr3, kctx_rsp, ksp_top, usr_rsp;
static int sys_ready;
static char line[256];
static int linen;

void irq_set_rsp0(u64 v);

/* ---- entrada y salida de ring 3 ---- */
__asm__(
    ".text\n"
    /* user_go(regs, cr3): guarda el contexto del kernel, cambia de PML4 y entra al proceso con sus registros */
    ".globl user_go\nuser_go:\n"
    " pushfq\n push %rbp\n push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
    " cli\n mov %rsp, kctx_rsp(%rip)\n mov %rsi, %cr3\n mov %rdi, %rsp\n"
    " pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rbp\n pop %rdi\n"
    " pop %rsi\n pop %rdx\n pop %rcx\n pop %rbx\n pop %rax\n iretq\n"
    /* user_back(x): vuelve (desde un syscall, una excepcion o el reloj) al bucle del kernel */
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

u64 user_go(struct uregs *r, u64 cr3);
void user_back(u64 x) __attribute__((noreturn));
extern void syscall_entry(void);

static void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static u64 rdmsr(u32 m) { u32 lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return ((u64)hi << 32) | lo; }
static void load_cr3(u64 v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }

static void sys_setup(void)
{
    if (sys_ready) return;
    wrmsr(0xC0000080, rdmsr(0xC0000080) | 1);                       /* EFER.SCE */
    /* STAR. La parte de SYSRET (bits 63:48) lleva 0x13, NO 0x10, y los dos bits de abajo importan:
     * los AMD meten el RPL 3 en CS pero NO en SS, y toman SS = ese campo + 8 tal cual. Con 0x10 el
     * programa de ring 3 se queda con SS = 0x18 (RPL 0); en cuanto llega el reloj, el IRET de vuelta
     * da #GP(0x18). Con 0x13 sale SS = 0x1B y CS = 0x23 en AMD y en Intel por igual.
     * (El manual de AMD lo dice: "los bits de RPL 49:48 deben inicializarse a 11b".) */
    wrmsr(0xC0000081, (0x13ull << 48) | (0x08ull << 32));           /* sysret CS=0x23 SS=0x1B; syscall CS=0x08 SS=0x10 */
    wrmsr(0xC0000082, (u64)(unsigned long)syscall_entry);           /* LSTAR */
    wrmsr(0xC0000084, 0x700);                                       /* SFMASK: sin IF, DF ni TF */
    sys_ready = 1;
}

/* ---- memoria del proceso ---- */
static u64 frame(struct proc *p)
{
    u64 a;
    if (p->off + 4096 > STAGE_OFF) return 0;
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

static int uok(u64 va, u64 n, int w)                /* [va, va+n) es del proceso uctx y esta mapeado? */
{
    u64 a, need = w ? 7 : 5;
    if (va < UBASE || va + n < va || va + n > UTOP) return 0;
    for (a = va & ~0xFFFull; a < va + n; a += 4096) {
        u64 *t = pte(uctx, a, 0);
        if (!t || (*t & need) != need) return 0;
    }
    return 1;
}

/* cadena del kernel -> usuario: comprueba y copia SOLO lo que ocupa (con su cero), nunca el buffer entero */
static int uput_str(u64 va, const char *s)
{
    int n = 0;
    while (s[n]) n++;
    if (!uok(va, (u64)n + 1, 1)) return -1;
    memcpy((char *)(unsigned long)va, s, (size_t)n + 1);
    return 0;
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

/* espacio nuevo y vacio (solo la parte del kernel) */
static int new_space(struct proc *p)
{
    p->off = KSTK;
    p->cr3 = frame(p);
    if (!p->cr3) return -1;
    ((u64 *)(unsigned long)p->cr3)[0] = ((const u64 *)(unsigned long)(kcr3 & ~0xFFFull))[0];
    p->brk = 0;
    p->mmap = UMMAP;
    return 0;
}

/* fork: copia todas las paginas del usuario de s a d */
static int copy_space(struct proc *s, struct proc *d)
{
    const u64 *l3 = (const u64 *)(unsigned long)(((const u64 *)(unsigned long)s->cr3)[1] & 0x000FFFFFFFFFF000ull);
    int i, j, k;
    if (!(((const u64 *)(unsigned long)s->cr3)[1] & 1)) return 0;
    for (i = 0; i < 512; i++) {
        const u64 *l2;
        if (!(l3[i] & 1)) continue;
        l2 = (const u64 *)(unsigned long)(l3[i] & 0x000FFFFFFFFFF000ull);
        for (j = 0; j < 512; j++) {
            const u64 *l1;
            if (!(l2[j] & 1)) continue;
            l1 = (const u64 *)(unsigned long)(l2[j] & 0x000FFFFFFFFFF000ull);
            for (k = 0; k < 512; k++) {
                u64 va = UBASE | ((u64)i << 30) | ((u64)j << 21) | ((u64)k << 12), *e;
                if (!(l1[k] & 1)) continue;
                if (mappage(d, va, (int)(l1[k] & 2))) return -1;
                e = pte(d, va, 0);
                memcpy((void *)(unsigned long)(*e & 0x000FFFFFFFFFF000ull),
                       (const void *)(unsigned long)(l1[k] & 0x000FFFFFFFFFF000ull), 4096);
            }
        }
    }
    return 0;
}

/* ---- ELF ---- */
struct eh { u8 id[16]; u16 type, machine; u32 ver; u64 entry, phoff, shoff; u32 flags; u16 ehs, phes, phn, shes, shn, shx; };
struct ph { u32 type, flags; u64 off, vaddr, paddr, filesz, memsz, align; };

static int elf_ok(const u8 *f, unsigned len)
{
    const struct eh *e = (const struct eh *)f;
    return len >= sizeof *e && e->id[0] == 0x7F && e->id[1] == 'E' && e->id[2] == 'L' && e->id[3] == 'F' &&
           e->id[4] == 2 && e->machine == 62 && (e->type == 2 || e->type == 3) && e->phoff + (u64)e->phn * e->phes <= len;
}

static u64 ax_phdr, ax_phnum, ax_entry;          /* para el auxv de la pila (musl los necesita) */

/* con el cr3 del proceso activo */
static int load_elf(struct proc *p, const u8 *f, unsigned len, u64 *entry)
{
    const struct eh *e = (const struct eh *)f;
    u64 min = ~0ull, bias, end = 0;
    int i;
    if (!elf_ok(f, len)) return -2;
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
        if (e->phoff >= h->off && e->phoff < h->off + h->filesz) ax_phdr = va + (e->phoff - h->off);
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
    ax_phnum = e->phn;
    ax_entry = *entry;
    p->brk = (end + 0xFFF) & ~0xFFFull;
    return 0;
}

/* pila inicial: argc, argv, envp vacio y auxv (AT_PAGESZ), como la deja Linux */
static u64 build_stack(struct proc *p, int argc, char **argv)
{
    u64 sp = USTACK, a, ptr[32], *w;
    int i, l;
    for (a = USTACK - USTK_SZ; a < USTACK; a += 4096)
        if (mappage(p, a, 1)) return 0;
    static const char *const env[] = { "PATH=/BIN", "HOME=/HOME/BOS", "TERM=linux", "SHELL=/BIN/BUSYBOX.ELF", "USER=bos", "LOGNAME=bos" };
    u64 eptr[6];
    if (argc > 31) argc = 31;
    for (i = 0; i < 6; i++) {
        l = (int)strlen(env[i]);
        sp -= (u64)l + 1;
        memcpy((void *)(unsigned long)sp, env[i], (size_t)l + 1);
        eptr[i] = sp;
    }
    for (i = 0; i < argc; i++) {
        l = (int)strlen(argv[i]);
        sp -= (u64)l + 1;
        memcpy((void *)(unsigned long)sp, argv[i], (size_t)l + 1);
        ptr[i] = sp;
    }
    {
        u64 rnd = (sp - 32) & ~15ull, aux[] = { 3, ax_phdr, 4, 56, 5, ax_phnum, 6, 4096, 7, 0, 9, ax_entry,
                                                 11, 0, 12, 0, 13, 0, 14, 0, 23, 0, 25, rnd, 0, 0 };
        int na = (int)(sizeof aux / sizeof aux[0]);
        for (i = 0; i < 16; i++) ((u8 *)(unsigned long)rnd)[i] = (u8)(rdtsc() >> (i & 7)) ^ (u8)(i * 77);   /* AT_RANDOM */
        sp = rnd - (u64)(1 + argc + 1 + 7 + na) * 8;
        sp &= ~15ull;
        w = (u64 *)(unsigned long)sp;
        w[0] = (u64)argc;
        for (i = 0; i < argc; i++) w[1 + i] = ptr[i];
        w[1 + argc] = 0;                                        /* fin de argv */
        for (i = 0; i < 6; i++) w[2 + argc + i] = eptr[i];      /* envp */
        w[8 + argc] = 0;
        for (i = 0; i < na; i++) w[9 + argc + i] = aux[i];      /* auxv como Linux */
    }
    return sp;
}

static void set_name(struct proc *p, const char *spec)
{
    int i, k = 0;
    for (i = 0; spec[i]; i++) if (spec[i] == '/' || spec[i] == ':') k = i + 1;
    for (i = 0; spec[k + i] && spec[k + i] != '.' && i < 11; i++) p->name[i] = spec[k + i];
    p->name[i] = 0;
}

static void fresh_regs(struct proc *p, u64 entry, u64 sp)
{
    memset(&p->regs, 0, sizeof p->regs);
    memset(p->fx, 0, sizeof p->fx);
    *(u16 *)p->fx = 0x37F;                      /* FCW por defecto */
    *(u32 *)(p->fx + 24) = 0x1F80;              /* MXCSR por defecto */
    p->regs.rip = entry;
    p->regs.rsp = sp;
    p->regs.cs = 0x23;
    p->regs.ss = 0x1B;
    p->regs.rflags = 0x202;
    p->fsbase = 0;
}

/* carga spec en p (que ya tiene banco). El archivo se lee en el area de paso del banco. 0 bien */
static int exec_into(struct proc *p, const char *spec, int argc, char **argv, int fresh)
{
    const u8 *img = (const u8 *)(unsigned long)(p->bank + STAGE_OFF);
    unsigned total = 0;
    int n, r;
    u64 entry = 0, sp;
    n = fs_read(spec, (char *)(unsigned long)img, (int)STAGE_MAX, &total);
    if (n < 0) return -1;
    if (total > STAGE_MAX) return -3;
    if (!elf_ok(img, (unsigned)n)) return -2;
    if (!fresh) load_cr3(kcr3);                 /* el espacio viejo se va a pisar */
    if (new_space(p)) return -3;
    load_cr3(p->cr3);
    uctx = p;
    r = load_elf(p, img, (unsigned)n, &entry);
    sp = r ? 0 : build_stack(p, argc, argv);
    load_cr3(cur ? cur->cr3 : kcr3);
    if (r || !sp) return r ? r : -3;
    fresh_regs(p, entry, sp);
    set_name(p, spec);
    for (n = 0; spec[n] && n < 95; n++) p->exe[n] = spec[n];
    p->exe[n] = 0;
    return 0;
}

/* ---- procesos ---- */
static struct proc *proc_new(int ppid)
{
    int i, best = -1;
    u64 bank;
    for (i = 0; i < MAXP; i++) {
        if (P[i].state == P_FREE) { best = i; break; }
        if (P[i].state == P_DONE && (best < 0 || P[i].npa < P[best].npa)) best = i;    /* la mas vieja ya terminada */
    }
    if (best < 0) return 0;
    bank = ram_api(RAM_ALLOC, 0, 1, "NPA");
    if (!bank) return 0;
    memset(&P[best], 0, sizeof P[best]);
    P[best].bank = bank;
    P[best].ppid = ppid;
    P[best].npa = next_npa++;
    return &P[best];
}

static void wake_pipes(void)                    /* algo cambio en un tubo: los que esperaban lo vuelven a intentar */
{
    int i;
    for (i = 0; i < MAXP; i++) if (P[i].state == P_PIPE) P[i].state = P_RUN;
}
static void fd_ref(int v)
{
    if (v >= 1 && v <= KFD) kref[v - 1]++;
    else if ((v & ~0xFF) == F_PR) pipes[v & 0xFF].rd++;
    else if ((v & ~0xFF) == F_PW) pipes[v & 0xFF].wr++;
    else if ((v & ~0xFF) == F_SOCK) socks[v & 0xFF].refs++;
}
static void sock_drop(int k);
struct usock;
static int ses_k;
static int ses_bn(struct usock *k, const char *m, u64 body, u32 blen);
static void ses_llena(struct usock *k, u32 espera);
static int fd_drop(int v)                      /* <0 si al cerrar no se pudo escribir el archivo */
{
    struct pipe *pp;
    if ((v & ~0xFF) == F_DIR) { dirs[v & 0xFF].used = 0; return 0; }
    if ((v & ~0xFF) == F_SOCK) { sock_drop(v & 0xFF); return 0; }
    if (v >= 1 && v <= KFD) { if (kref[v - 1] && !--kref[v - 1]) return fd_close(v - 1); return 0; }
    if ((v & ~0xFF) != F_PR && (v & ~0xFF) != F_PW) return 0;
    pp = &pipes[v & 0xFF];
    if ((v & ~0xFF) == F_PR) pp->rd--; else pp->wr--;
    if (pp->rd <= 0 && pp->wr <= 0) pp->used = 0;
    wake_pipes();
    return 0;
}

static int live(const struct proc *p) { return p->state == P_RUN || p->state >= P_WAIT; }

/* termina p con el estado st (codigo para wait) */
static void release(struct proc *p, int st)
{
    int i;
    for (i = 0; i < NFD; i++) { fd_drop(p->fd[i]); p->fd[i] = 0; }
    ram_api(RAM_FREE, p->bank, 0, 0);
    p->bank = 0;
    p->code = st;
    p->state = p->ppid <= 2 ? P_DONE : P_ZOMBIE;
    for (i = 0; i < MAXP; i++) {
        if (P[i].ppid != p->npa || P[i].state == P_FREE) continue;
        P[i].ppid = 1;                          /* los huerfanos pasan al kernel */
        if (P[i].state == P_ZOMBIE) P[i].state = P_DONE;
    }
    for (i = 0; i < MAXP; i++)                  /* el padre que esperaba se despierta (y repite wait4) */
        if (P[i].npa == p->ppid && P[i].state == P_WAIT) P[i].state = P_RUN;
}

static struct proc *by_npa(int n)
{
    int i;
    for (i = 0; i < MAXP; i++)
        if (P[i].state != P_FREE && P[i].npa == n) return &P[i];
    return 0;
}

static u64 epoch0, ticks0;                     /* hora real: ver rtc_init */

static int strcmp_(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }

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
static char *pad_(char *o, const char *s, int w) { int n = 0; while (*s) { *o++ = *s++; n++; } while (n++ < w) *o++ = ' '; return o; }

/* linea i del comando NPA (0 = no hay mas) */
int npa_line(int i, char *out)
{
    static const char *const fixed[3] = { "KERNEL", "BASIC", "ESCRITORIO" };
    static const char *const st[] = { "", "CORRIENDO", "TERMINO", "ZOMBI", "ESPERA HIJO", "DURMIENDO", "LEE TECLADO", "ESPERA TUBO" };
    char *o = out;
    int k, n = 0;
    if (i == 0) { cat_(o, "NPA PADRE NOMBRE      USER  ESTADO")[0] = 0; return 1; }
    if (i <= 3) {
        o = itoa_(o, i);
        o = cat_(o, "   -     ");
        o = pad_(o, fixed[i - 1], 12);
        o = cat_(o, "ring0 ");
#ifdef BOS_MINI
        o = cat_(o, i == 1 ? "VIVO" : "NO EN EL BOS KERNEL");
#else
        o = cat_(o, i == 3 && !vga_gui_active() ? "APAGADO" : "VIVO");
#endif
        *o = 0;
        return 1;
    }
    for (k = 0; k < MAXP; k++) {
        struct proc *p = &P[k];
        if (!p->state || n++ != i - 4) continue;
        o = pad_(itoa_(o, p->npa), "", 0);
        while (o - out < 4) *o++ = ' ';
        o = itoa_(o, p->ppid);
        while (o - out < 10) *o++ = ' ';
        o = pad_(o, p->name, 12);
        o = pad_(o, p->uid ? "bos" : "root", 6);
        o = cat_(o, p == cur ? "CORRIENDO" : st[p->state]);
        if (p->state == P_DONE || p->state == P_ZOMBIE) {
            o = cat_(o, (p->code & 0x7F) ? "  SENAL " : "  CODIGO ");
            o = itoa_(o, (p->code & 0x7F) ? (p->code & 0x7F) : (p->code >> 8) & 0xFF);
        }
        *o = 0;
        return 1;
    }
    return 0;
}

/* hora real (para date, ls -l...): el reloj CMOS al lanzar la sesion + lo que corrio el reloj desde entonces */
static int cmos(int r) { outb(0x70, (u8)r); return inb(0x71); }
static u64 rtc_epoch(void)                       /* la hora de la placa, en UTC (segundos desde 1970) */
{
    int b, s_, mi, h, d, mo, y;
    long days;
    for (b = 0; b < 100000 && (cmos(0x0A) & 0x80); b++) ;                 /* que no este a media actualizacion */
    s_ = cmos(0); mi = cmos(2); h = cmos(4); d = cmos(7); mo = cmos(8); y = cmos(9); b = cmos(0x0B);
    if (!(b & 4)) {                             /* BCD */
        s_ = (s_ & 15) + (s_ >> 4) * 10; mi = (mi & 15) + (mi >> 4) * 10; h = (h & 15) + ((h & 0x70) >> 4) * 10;
        d = (d & 15) + (d >> 4) * 10; mo = (mo & 15) + (mo >> 4) * 10; y = (y & 15) + (y >> 4) * 10;
    }
    y += 2000;
    {   /* dias desde 1970-01-01 (algoritmo de dias civiles) */
        int yy = mo <= 2 ? y - 1 : y, era = yy / 400, yoe = yy - era * 400, mp = (mo + 9) % 12;
        int doy = (153 * mp + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        days = (long)era * 146097 + doe - 719468;
    }
    return (u64)days * 86400 + (u64)h * 3600 + (u64)mi * 60 + (u64)s_ - (u64)(long)reloj_utc_resta();   /* siempre en UTC (ZONA, 0008) */
}
u32 reloj_utc(void) { return (u32)rtc_epoch(); }
static void rtc_init(void) { epoch0 = rtc_epoch(); ticks0 = irq_ticks; }
static u64 now_ms(void) { return epoch0 * 1000 + (irq_ticks - ticks0); }

/* ---- llamadas al sistema (numeros de Linux x86-64) ---- */
struct sregs { u64 r15, r14, r13, r12, rbp, rbx, r9, r8, r10, rdx, rsi, rdi, rax, rcx, r11, rsp; };

#define E_PERM   1
#define E_NOENT  2
#define E_SRCH   3
#define E_NOEXEC 8
#define E_BADF   9
#define E_CHILD  10
#define E_AGAIN  11
#define E_NOMEM  12
#define E_FAULT  14
#define E_INVAL  22
#define E_MFILE  24
#define E_NOTTY  25
#define E_NOSYS  38
#define E_PIPE   32
#define BLOCK    (-1000)                         /* el syscall tiene que esperar (tubo lleno o vacio) */
#define BLOCK_T  (-1001)                         /* esperar unos ms y repetir (socket TCP sin datos todavia) */

/* guarda los registros del syscall en cur->regs (para dejar el proceso y seguir despues en rip con rax) */
static void save_sregs(struct proc *p, const struct sregs *r, u64 rip, u64 rax)
{
    struct uregs *u = &p->regs;
    u->r15 = r->r15; u->r14 = r->r14; u->r13 = r->r13; u->r12 = r->r12; u->rbp = r->rbp; u->rbx = r->rbx;
    u->r9 = r->r9; u->r8 = r->r8; u->r10 = r->r10; u->rdx = r->rdx; u->rsi = r->rsi; u->rdi = r->rdi;
    u->r11 = r->r11; u->rcx = r->rcx; u->rax = rax; u->rip = rip;
    u->cs = 0x23; u->ss = 0x1B; u->rflags = r->r11 | 0x200; u->rsp = r->rsp;
}

/* ---- la consola como terminal de Linux: termios, secuencias ANSI y UTF-8 ---- */
#define T_ISIG   0x1
#define T_ICANON 0x2
#define T_ECHO   0x8
static int line_ready, rqn;                     /* linea lista (consola por lineas) / bytes en rq (tecla por tecla) */
static u8 rq[64];
static u8 tio[60];                              /* struct termios que pidio el programa (TCSETS) */
static u32 tio_lflag(void) { return *(u32 *)(tio + 12); }
static void tio_reset(void)
{
    memset(tio, 0, sizeof tio);
    *(u32 *)(tio + 0) = 0x500;                  /* iflag: ICRNL | IXON */
    *(u32 *)(tio + 4) = 0x5;                    /* oflag: OPOST | ONLCR */
    *(u32 *)(tio + 8) = 0xBF;                   /* cflag */
    *(u32 *)(tio + 12) = 0x8A3B;                /* lflag: ISIG ICANON ECHO ECHOE ... */
    tio[17 + 6] = 1;                            /* VMIN */
}

static int ans_st, ans_n, ans_q, ans_p[8], fg0, bg0, u8_need;
static u32 u8_cp;
static void con_raw(int c) { vga_putc((char)c); }
static void con_fill_to(int r1, int c1)         /* espacios desde el cursor hasta (r1, c1) sin mover el cursor */
{
    int r0 = vga_row(), c0 = vga_col(), r = r0, c = c0, w = vga_cols();
    while (r < r1 || (r == r1 && c < c1)) {
        vga_locate(c, r);
        vga_putc(' ');
        if (++c >= w) { c = 0; r++; }
    }
    vga_locate(c0, r0);
}
static void ans_sgr(void)
{
    static const u8 lo[8] = { 0, 2, 5, 7, 14, 4, 3, 1 }, hi[8] = { 11, 10, 13, 7, 14, 4, 3, 1 };   /* ANSI -> paleta C64 */
    int i;
    if (!ans_n) ans_p[ans_n++] = 0;
    for (i = 0; i < ans_n; i++) {
        int p = ans_p[i];
        if ((p == 38 || p == 48) && i + 2 < ans_n && ans_p[i + 1] == 5) {     /* 38;5;N / 48;5;N: N < 16 = la paleta tal cual */
            if (p == 38) vga_set_fg(ans_p[i + 2] & 15); else vga_set_bg(ans_p[i + 2] & 15);
            i += 2;
            continue;
        }
        if (p == 0) { vga_set_fg(fg0); vga_set_bg(bg0); con_raw(146); }
        else if (p == 7) con_raw(18);
        else if (p == 27) con_raw(146);
        else if (p >= 30 && p <= 37) vga_set_fg(lo[p - 30]);
        else if (p >= 90 && p <= 97) vga_set_fg(hi[p - 90]);
        else if (p == 39) vga_set_fg(fg0);
    }
}
static void ans_csi(int f)
{
    int a = ans_n > 0 && ans_p[0] ? ans_p[0] : 1, r = vga_row(), c = vga_col(), H = vga_rows(), W = vga_cols();
    if (ans_q) { if (f == 'l' || f == 'h') { if (ans_n && ans_p[0] == 25) vga_cursor_show(f == 'h'); } return; }
    switch (f) {
    case 'H': case 'f': vga_locate((ans_n > 1 && ans_p[1] ? ans_p[1] : 1) - 1, (ans_n > 0 && ans_p[0] ? ans_p[0] : 1) - 1); break;
    case 'A': vga_locate(c, r - a); break;
    case 'B': vga_locate(c, r + a); break;
    case 'C': vga_locate(c + a, r); break;
    case 'D': vga_locate(c - a, r); break;
    case 'G': vga_locate(a - 1, r); break;
    case 'd': vga_locate(c, a - 1); break;
    case 'J':
        if (ans_n && ans_p[0] == 2) { vga_clear(); vga_locate(c, r); }
        else if (!ans_n || !ans_p[0]) con_fill_to(H - 1, W - 1);
        break;
    case 'K':
        if (ans_n && ans_p[0] == 2) { vga_locate(0, r); con_fill_to(r, W - 1); vga_locate(c, r); }
        else if (ans_n && ans_p[0] == 1) { vga_locate(0, r); con_fill_to(r, c); vga_locate(c, r); }
        else con_fill_to(r, W - 1);
        break;
    case 'm': ans_sgr(); break;
    }
}
static int sv_r, sv_c;
/* UTF-8 -> la fuente de la BIOS (CP437); lo que no tiene letra sale sin acento o como '?' */
static void con_cp(u32 cp)
{
    static const u16 m[][2] = { {0xE1,160},{0xED,161},{0xF3,162},{0xFA,163},{0xF1,164},{0xD1,165},{0xBF,168},{0xA1,173},
                                {0xAA,166},{0xBA,167},{0xB0,248},{0xAB,174},{0xBB,175},{0xB7,250},{0xC6,146},{0xE6,145} };
    static const char *const plain = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    unsigned i;
    for (i = 0; i < sizeof m / sizeof m[0]; i++) if (m[i][0] == cp) { con_raw(m[i][1]); return; }
    if (cp >= 0xC0 && cp <= 0xFF) { con_raw(plain[cp - 0xC0]); return; }
    if (cp == 0x2500 || cp == 0x2501) { con_raw('-'); return; }
    if (cp == 0x2502 || cp == 0x2503) { con_raw('|'); return; }
    con_raw(cp < 0x2500 || cp > 0x257F ? '?' : '+');
}
static void con_out(u8 c)
{
    if (u8_need) {                              /* continuacion de un caracter UTF-8 */
        if ((c & 0xC0) == 0x80) { u8_cp = (u8_cp << 6) | (c & 0x3F); if (!--u8_need) con_cp(u8_cp); return; }
        u8_need = 0;
        con_raw('?');
    }
    if (ans_st == 1) {                          /* despues de ESC */
        ans_st = 0;
        if (c == '[') { ans_st = 2; ans_n = 0; ans_q = 0; ans_p[0] = 0; }
        else if (c == '7') { sv_r = vga_row(); sv_c = vga_col(); }
        else if (c == '8') vga_locate(sv_c, sv_r);
        else if (c == 'c') { vga_clear(); vga_set_fg(fg0); }
        return;
    }
    if (ans_st == 2) {                          /* ESC [ parametros ; ... final */
        if (c == '?' || c == '>') { ans_q = 1; return; }
        if (c >= '0' && c <= '9') { if (!ans_n) ans_n = 1; if (ans_n <= 8) ans_p[ans_n - 1] = ans_p[ans_n - 1] * 10 + (c - '0'); return; }
        if (c == ';') { if (!ans_n) ans_n = 1; if (ans_n < 8) ans_p[ans_n++] = 0; return; }
        ans_st = 0;
        if (c >= 0x40 && c <= 0x7E) ans_csi(c);
        return;
    }
    if (c == 0x1B) { ans_st = 1; return; }
    if (c >= 0xC0) { u8_need = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; u8_cp = c & (c >= 0xF0 ? 7 : c >= 0xE0 ? 15 : 31); return; }
    if (c >= 0x80) { con_raw('?'); return; }
    if (c < 32 && c != '\n' && c != '\r' && c != '\b' && c != '\t') return;     /* el resto no es de PETSCII aqui */
    con_raw(c);
}

/* poll/select: el descriptor esta listo para leer (w = 0) o escribir (w = 1)? */
static int fd_ready(int fd, int w)
{
    int v = fd >= 0 && fd < NFD ? cur->fd[fd] : 0;
    if (!v) return 0;
    if (v == F_CONS) return w || (cur->lbp < cur->lbn) || ((tio_lflag() & T_ICANON) ? line_ready == 1 : rqn > 0);
    if ((v & ~0xFF) == F_PR) return !w && (pipes[v & 0xFF].cnt || pipes[v & 0xFF].wr <= 0);
    if ((v & ~0xFF) == F_PW) return w && (pipes[v & 0xFF].cnt < PIPESZ || pipes[v & 0xFF].rd <= 0);
    if ((v & ~0xFF) == F_SOCK) {
        struct usock *k = &socks[v & 0xFF];
        if (k->st == SK_LISTEN) return !w && k->nq > 0;
        if (k->st == SK_CONN) {
            if (w) return k->pout >= 0 && (pipes[k->pout].cnt < PIPESZ || pipes[k->pout].rd <= 0);
            return k->pin < 0 || pipes[k->pin].cnt || pipes[k->pin].wr <= 0;
        }
        if (k->dom == 2 && k->type == 2) return w || k->nd > 0;
        if (k->st == SK_SES) {
            if (w) return 1;
            ses_llena(k, 0);
            return k->resppos < k->resplen || k->fin;
        }
        return k->st == SK_NEW ? w : 1;         /* TCP: el read hace la ida y vuelta (bloquea lo que tarde BN) */
    }
    return 1;
}

static long pipe_write(struct pipe *pp, u64 buf, u64 n)
{
    u64 i;
    if (pp->rd <= 0) return -E_PIPE;            /* nadie lee */
    if (!n) return 0;
    if (pp->cnt >= PIPESZ) return BLOCK;
    for (i = 0; i < n && pp->cnt < PIPESZ; i++, pp->cnt++)
        pp->buf[(pp->head + pp->cnt) % PIPESZ] = ((const u8 *)(unsigned long)buf)[i];
    wake_pipes();
    return (long)i;
}
static long sock_write(int k, u64 buf, u64 n, u64 to, u64 tolen);

static long do_write(int fd, u64 buf, u64 n)
{
    u64 i;
    int v;
    if (fd < 0 || fd >= NFD || !(v = cur->fd[fd])) return -E_BADF;
    if (!n) return 0;                           /* musl manda pedazos vacios en writev (a veces con direccion 0) */
    if (!uok(buf, n, 0)) return -E_FAULT;
    if (v == F_CONS) {
        for (i = 0; i < n; i++) con_out(((const u8 *)(unsigned long)buf)[i]);
        return (long)n;
    }
    if ((v & ~0xFF) == F_PW) return pipe_write(&pipes[v & 0xFF], buf, n);
    if ((v & ~0xFF) == F_SOCK) return sock_write(v & 0xFF, buf, n, 0, 0);
    if (v < 1 || v > KFD) return -E_BADF;
    return fd_write(v - 1, (const void *)(unsigned long)buf, (int)n);
}

static long do_read_pipe(struct pipe *pp, u64 buf, u64 n)
{
    u64 i;
    if (!pp->cnt) return pp->wr <= 0 ? 0 : BLOCK;      /* vacio: fin si ya nadie escribe */
    for (i = 0; i < n && pp->cnt; i++, pp->cnt--, pp->head = (pp->head + 1) % PIPESZ)
        ((u8 *)(unsigned long)buf)[i] = pp->buf[pp->head];
    wake_pipes();
    return (long)i;
}

/* ---------------- sockets (ver la tabla socks arriba) ---------------- */
static void scopy_(char *d, const char *s, int max) { int i = 0; while (s[i] && i < max - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static char *utoa_(char *o, unsigned v)          /* decimal, sin el 0 del final; devuelve el final */
{
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *o++ = t[--n];
    return o;
}
static int sock_new(int dom, int type)
{
    int k;
    for (k = 0; k < NSOCK && socks[k].used; k++) ;
    if (k >= NSOCK) return -1;
    memset(&socks[k], 0, sizeof socks[k]);
    socks[k].used = 1; socks[k].refs = 1; socks[k].dom = dom; socks[k].type = type;
    socks[k].pin = socks[k].pout = -1;
    return k;
}
static int pipe_new(void)
{
    int k;
    for (k = 0; k < NPIPE && pipes[k].used; k++) ;
    if (k >= NPIPE) return -1;
    memset(&pipes[k], 0, sizeof pipes[k] - PIPESZ);
    pipes[k].used = 1; pipes[k].rd = 1; pipes[k].wr = 1;
    return k;
}
static void pipe_side(int k, int wr)              /* soltar el extremo de leer (0) o de escribir (1) de un tubo */
{
    if (k < 0) return;
    if (wr) pipes[k].wr--; else pipes[k].rd--;
    if (pipes[k].rd <= 0 && pipes[k].wr <= 0) pipes[k].used = 0;
}
static void bn_off(void);
static void sock_drop(int k)
{
    struct usock *o = &socks[k];
    int i;
    if (!o->used || --o->refs > 0) return;
    pipe_side(o->pin, 0);
    pipe_side(o->pout, 1);
    for (i = 0; i < o->nq; i++) sock_drop(o->q[i]);   /* conexiones que nadie acepto: el otro lado ve EOF */
    if (o->st == SK_SES && ses_k == k) {           /* soltar la conexion de BN */
        if (!o->fin) ses_bn(o, "TCP-CIERRA", 0, 0);
        ses_k = -1;
    }
    if (o->bank) ram_api(RAM_FREE, o->bank, 0, 0);
    o->used = 0;
    if (o->dom == 2) {                              /* era el ultimo de red? entonces se apaga la tarjeta */
        int i, quedan = 0;
        for (i = 0; i < NSOCK; i++) quedan += socks[i].used && socks[i].dom == 2;
        if (!quedan) bn_off();
    }
    wake_pipes();
}
/* un descriptor libre para el socket k (si no hay, se suelta el socket) */
static long sock_fd(int k, int nonblock)
{
    int f;
    for (f = 0; f < NFD && cur->fd[f]; f++) ;
    if (f >= NFD) { sock_drop(k); return -E_MFILE; }
    socks[k].nonblock = nonblock;
    cur->fd[f] = F_SOCK | k;
    return f;
}
static struct usock *sock_of(u64 fd)
{
    int v = fd < NFD ? cur->fd[fd] : 0;
    return (v & ~0xFF) == F_SOCK ? &socks[v & 0xFF] : 0;
}
/* nombre de un sockaddr_un: "ruta" o "@abstracto". 0 bien */
static int un_name(u64 va, u64 len, char *out)
{
    const u8 *a = (const u8 *)(unsigned long)va;
    int i, n = 0;
    if (len < 3 || len > 110 || !uok(va, len, 0) || a[0] != 1) return -1;
    if (a[2] == 0) { out[n++] = '@'; for (i = 3; i < (int)len && n < 63; i++) out[n++] = (char)(a[i] ? a[i] : '_'); }
    else for (i = 2; i < (int)len && a[i] && n < 63; i++) out[n++] = (char)a[i];
    out[n] = 0;
    return n > (out[0] == '@') ? 0 : -1;
}
static int un_find(const char *name)
{
    int k;
    for (k = 0; k < NSOCK; k++)
        if (socks[k].used && socks[k].dom == 1 && socks[k].st == SK_LISTEN && !strcmp_(socks[k].name, name)) return k;
    return -1;
}

/* BN en modo raw, como el syscall 402. Entre llamadas se guardan el DHCP, la MAC del gateway y la tarjeta
 * encendida (nicbank), como hace NetSurf: si no, cada pregunta DNS repetia el arranque de la tarjeta y el DHCP, y
 * musl se cansaba de esperar ("Try again"). La tarjeta se apaga cuando se cierra el ultimo socket de red. */
static struct { u32 ip, mask, gw, dns; u8 gwmac[6], gwmac_ok; u64 nicbank; } bnc;
static void bn_net_args(const char *h, const void *p)
{
    extern char net_args[];
    u64 v = (u64)(unsigned long)p;
    int i, sh;
    for (i = 0; h[i]; i++) net_args[i] = h[i];
    for (sh = 60; sh >= 0; sh -= 4) net_args[i++] = "0123456789abcdef"[(v >> sh) & 15];
    net_args[i] = 0;
}
static void bn_off(void)                          /* apagar la tarjeta que dejo encendida bn_call */
{
    extern char net_args[];
    static struct bnraw br;
    if (!bnc.nicbank) return;
    memset(&br, 0, sizeof br);
    br.magic = BNRAW_MAGIC; br.size = sizeof br; br.nicbank = bnc.nicbank;
    bn_net_args("@bnm raw-close 0x", &br);
    mod_exec("BN.APP", 0);
    net_args[0] = 0;
    memset(&bnc, 0, sizeof bnc);
}
static int bn_call(struct bnraw *br)
{
    extern char net_args[];
    long n;
    br->ip = bnc.ip; br->mask = bnc.mask; br->gw = bnc.gw; br->dns = bnc.dns;
    memcpy(br->gwmac, bnc.gwmac, 6); br->gwmac_ok = bnc.gwmac_ok;
    br->nicbank = bnc.nicbank;
    bn_net_args("@bnm raw 0x", br);
    n = mod_exec("BN.APP", 0);
    net_args[0] = 0;
    bnc.ip = br->ip; bnc.mask = br->mask; bnc.gw = br->gw; bnc.dns = br->dns;
    memcpy(bnc.gwmac, br->gwmac, 6); bnc.gwmac_ok = br->gwmac_ok;
    bnc.nicbank = br->nicbank;
    if (n < 0) return -5;
    if (br->err == BNRAW_NONIC) return -19;         /* ENODEV */
    if (br->err == BNRAW_NODHCP) return -101;       /* ENETUNREACH */
    if (br->err != BNRAW_OK && br->err != BNRAW_SMALL) return -111;   /* ECONNREFUSED */
    return 0;
}
static char *ip_txt(char *o, u32 ip)              /* "a.b.c.d" (ip en orden de red) */
{
    int i;
    for (i = 0; i < 4; i++) {
        o = utoa_(o, (ip >> (i * 8)) & 255);
        if (i < 3) *o++ = '.';
    }
    *o = 0;
    return o;
}
/* la ida y vuelta de un socket TCP: manda lo juntado y recibe hasta que el servidor cierra */
static void sock_tcp(struct usock *k)
{
    static struct bnraw br;
    static char url[48];
    char *o = url;
    const char *t = "tcp://";
    while (*t) *o++ = *t++;
    o = ip_txt(o, k->ip);
    *o++ = ':';
    o = utoa_(o, ((k->port & 255) << 8) | (k->port >> 8));
    *o = 0;
    memset(&br, 0, sizeof br);
    br.magic = BNRAW_MAGIC; br.size = sizeof br;
    br.method = (u64)(unsigned long)"TCP";
    br.url = (u64)(unsigned long)url;
    br.body = k->bank; br.bodylen = k->reqlen;
    br.buf = k->bank + SK_REQ; br.cap = 0x4000000u - SK_REQ - 1;
    k->err = bn_call(&br);
    k->resplen = k->err ? 0 : br.len;
    k->resppos = 0;
    k->st = SK_DONE;
}
/* DNS por BN: la pregunta (A o AAAA) llega por sendto al puerto 53 y la respuesta queda en dq para recvfrom */
static void sock_dns(struct usock *k, const u8 *q, int n)
{
    static struct bnraw br;
    char name[128];
    int i = 12, o = 0, qt, end;
    u8 *r;
    u32 ip = 0;
    if (n < 17 || k->nd >= 2) return;
    while (i < n && q[i] && o < 120) {               /* etiquetas -> "www.ejemplo.com" */
        int l = q[i++];
        if (l > 63 || i + l > n) return;
        if (o) name[o++] = '.';
        while (l--) name[o++] = (char)q[i++];
    }
    name[o] = 0;
    if (i + 5 > n || !o) return;
    end = i + 5;                                    /* el 0 del nombre, tipo y clase */
    qt = q[i + 1] << 8 | q[i + 2];
    if (qt == 1) {
        memset(&br, 0, sizeof br);
        br.magic = BNRAW_MAGIC; br.size = sizeof br;
        br.method = (u64)(unsigned long)"DNS";
        br.url = (u64)(unsigned long)name;
        br.buf = (u64)(unsigned long)name; br.cap = 1;     /* BN no escribe nada en buf con DNS */
        if (bn_call(&br) == 0) ip = (u32)br.status;
    }
    r = k->dq[k->nd].d;
    memcpy(r, q, (size_t)end);
    r[2] = 0x81; r[3] = (qt == 1 && !ip) ? 0x83 : 0x80;   /* respuesta, recursion; 3 = no existe */
    r[6] = 0; r[7] = ip ? 1 : 0;                    /* respuestas */
    r[8] = r[9] = r[10] = r[11] = 0;
    o = end;
    if (ip) {
        static const u8 ans[] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 1, 0x2C, 0, 4 };   /* puntero, A, IN, 300 s, 4 */
        memcpy(r + o, ans, sizeof ans); o += sizeof ans;
        memcpy(r + o, &ip, 4); o += 4;
    }
    k->dq[k->nd].len = o;
    k->nd++;
}

/* ---- la conexion que se queda abierta (SK_SES): TCP-ABRE / TCP-MANDA / TCP-LEE / TCP-CIERRA de BN ----
 * Lo que llega se deja en el banco del socket (k->bank + SK_REQ, de resppos a resplen) hasta que el programa lo lee. */
static int ses_k = -1;                          /* el socket que tiene la conexion de BN (una a la vez) */
#define SES_LEE 0x100000u                       /* lo mas que se trae por llamada */
static int ses_bn(struct usock *k, const char *m, u64 body, u32 blen)
{
    static struct bnraw br;
    static char url[48];
    char *o = url;
    const char *t = "tcp://";
    int e;
    while (*t) *o++ = *t++;
    o = ip_txt(o, k->ip);
    *o++ = ':';
    o = utoa_(o, ((k->port & 255) << 8) | (k->port >> 8));
    *o = 0;
    memset(&br, 0, sizeof br);
    br.magic = BNRAW_MAGIC; br.size = sizeof br;
    br.method = (u64)(unsigned long)m;
    br.url = (u64)(unsigned long)url;
    br.body = body; br.bodylen = blen;
    br.buf = k->bank + SK_REQ; br.cap = SES_LEE;
    e = bn_call(&br);
    if (e) return e;
    if (m[4] == 'L') { k->resppos = 0; k->resplen = br.len; }
    if (br.status) k->fin = br.status;          /* 1 cerro bien, 2 se corto */
    return (int)br.len;
}
static int ses_abre(int ks)
{
    struct usock *k = &socks[ks];
    int e;
    if (!k->bank && !(k->bank = ram_api(RAM_ALLOC, 0, 2, "SOCKET"))) return -E_NOMEM;
    if ((e = ses_bn(k, "TCP-ABRE", 0, 0)) < 0) return e;
    k->st = SK_SES; k->fin = 0; k->resplen = k->resppos = 0; k->ult = 0;
    ses_k = ks;
    return 0;
}
/* traer lo que haya llegado (si ya no queda nada por leer); espera = cuantos ms aguantar si no hay nada */
static void ses_llena(struct usock *k, u32 espera)
{
    if (k->resppos < k->resplen || k->fin) return;
    if (!espera && irq_ticks - k->ult < 20) return;   /* poll cada 5 ms: no cargar BN tan seguido */
    k->ult = irq_ticks;
    if (ses_bn(k, "TCP-LEE", 0, espera) < 0) k->fin = 2;
}

static long sock_write(int ks, u64 buf, u64 n, u64 to, u64 tolen)
{
    struct usock *k = &socks[ks];
    if (k->dom == 1) {
        if (k->st != SK_CONN) return -107;          /* ENOTCONN */
        if (k->pout < 0) return -E_PIPE;
        return pipe_write(&pipes[k->pout], buf, n);
    }
    if (k->type == 2) {                             /* UDP: solo DNS */
        u16 port = k->port;
        if (to && tolen >= 8 && uok(to, 8, 0)) { port = *(const u16 *)(unsigned long)(to + 2); k->ip = *(const u32 *)(unsigned long)(to + 4); k->port = port; }
        if (port != 0x3500) return -101;            /* 53 en orden de red; lo demas: ENETUNREACH */
        if (n > 512) n = 512;
        sock_dns(k, (const u8 *)(unsigned long)buf, (int)n);
        return (long)n;
    }
    if (k->st == SK_SES) {                          /* conexion abierta: se manda ya */
        int r;
        if (k->fin) return -E_PIPE;
        if (n > SK_REQ) n = SK_REQ;
        memcpy((void *)(unsigned long)k->bank, (const void *)(unsigned long)buf, (size_t)n);
        r = ses_bn(k, "TCP-MANDA", k->bank, (u32)n);
        if (r < 0) return r;
        if (!r && n) return -E_PIPE;
        return r;
    }
    if (k->st == SK_DONE) return -E_PIPE;           /* ya se hizo la ida y vuelta */
    if (k->st != SK_INET) return -107;
    if (!k->bank && !(k->bank = ram_api(RAM_ALLOC, 0, 2, "SOCKET"))) return -E_NOMEM;
    if (k->reqlen + n > SK_REQ) n = SK_REQ - k->reqlen;
    if (!n) return -105;                            /* ENOBUFS */
    memcpy((void *)(unsigned long)(k->bank + k->reqlen), (const void *)(unsigned long)buf, (size_t)n);
    k->reqlen += (u32)n;
    return (long)n;
}
static long sock_read(int ks, u64 buf, u64 n, u64 from, u64 fromlenp)
{
    struct usock *k = &socks[ks];
    if (k->dom == 1) {
        if (k->st != SK_CONN) return -107;
        if (k->pin < 0) return 0;
        {   long r = do_read_pipe(&pipes[k->pin], buf, n);
            if (r == BLOCK && k->nonblock) return -E_AGAIN;
            return r; }
    }
    if (k->type == 2) {
        int l, i;
        if (!k->nd) return -E_AGAIN;
        l = k->dq[0].len;
        if ((u64)l > n) l = (int)n;
        memcpy((void *)(unsigned long)buf, k->dq[0].d, (size_t)l);
        for (i = 1; i < k->nd; i++) k->dq[i - 1] = k->dq[i];
        k->nd--;
        if (from && fromlenp && uok(fromlenp, 4, 1) && *(u32 *)(unsigned long)fromlenp >= 16 && uok(from, 16, 1)) {
            u8 *sa = (u8 *)(unsigned long)from;     /* del servidor al que se pregunto (musl lo compara) */
            memset(sa, 0, 16); sa[0] = 2; memcpy(sa + 2, &k->port, 2); memcpy(sa + 4, &k->ip, 4);
            *(u32 *)(unsigned long)fromlenp = 16;
        }
        return l;
    }
    if (k->st == SK_SES) {
        ses_llena(k, 40);
        if (k->resppos >= k->resplen) {
            if (k->fin == 2) { k->fin = 1; return -104; }  /* ECONNRESET (una vez; despues EOF) */
            if (k->fin) return 0;
            return k->nonblock ? -E_AGAIN : BLOCK_T;
        }
    } else {
        if (k->st == SK_INET) sock_tcp(k);
        if (k->st != SK_DONE) return -107;
    }
    if (k->err) { long e = k->err; k->err = 0; return e; }
    if (k->resppos >= k->resplen) return 0;
    if (n > k->resplen - k->resppos) n = k->resplen - k->resppos;
    memcpy((void *)(unsigned long)buf, (const void *)(unsigned long)(k->bank + SK_REQ + k->resppos), (size_t)n);
    k->resppos += (u32)n;
    return (long)n;
}

static long take_line(struct proc *p, char *dst, u64 n)            /* lo que quede de la linea ya escrita */
{
    u64 got = 0;
    while (got < n && p->lbp < p->lbn) dst[got++] = p->lb[p->lbp++];
    return (long)got;
}

/* ruta de un programa de Linux -> ruta de BASIC-OS: "/BIN/X" -> "HD0.1:/BIN/X", relativas desde la carpeta actual,
 * con . y .. resueltos. Las que ya traen unidad ("HD1.1:/...") pasan tal cual. 0 bien */
static int upath(u64 va, char *out, int max)
{
    char in[96], tmp[160], *seg[24];
    int n = 0, i, k;
    if (ustr(va, in, sizeof in)) return -1;
    if (!strcmp_(in, "/proc/self/exe")) {       /* busybox se vuelve a ejecutar asi para correr un applet */
        for (k = 0; cur->exe[k] && k < max - 1; k++) out[k] = cur->exe[k];
        out[k] = 0;
        return 0;
    }
    for (i = 0; in[i]; i++) if (in[i] == ':') { for (k = 0; in[k] && k < max - 1; k++) out[k] = in[k]; out[k] = 0; return 0; }
    k = 0;
    if (in[0] != '/') for (i = 0; cur->cwd[i] && k < 80; i++) tmp[k++] = cur->cwd[i];
    tmp[k++] = '/';
    for (i = 0; in[i] && k < 158; i++) tmp[k++] = in[i];
    tmp[k] = 0;
    for (i = 0; tmp[i];) {                      /* partir en pedazos y resolver . y .. */
        while (tmp[i] == '/') tmp[i++] = 0;
        if (!tmp[i]) break;
        if (n < 24) seg[n++] = tmp + i;
        while (tmp[i] && tmp[i] != '/') i++;
        if (!strcmp_(seg[n - 1], ".")) n--;
        else if (!strcmp_(seg[n - 1], "..")) { n--; if (n > 0) n--; }
    }
    for (k = 0; cur->drv[k] && k < max - 2; k++) out[k] = cur->drv[k];
    if (!n) out[k++] = '/';
    for (i = 0; i < n; i++) {
        const char *p = seg[i];
        out[k++] = '/';
        while (*p && k < max - 1) out[k++] = *p++;
    }
    out[k] = 0;
    return 0;
}

static void nocb(const char *n, unsigned s_, int d) { (void)n; (void)s_; (void)d; }

/* ---- usuarios: bos (1000) y root (0, con sudo). Lo del sistema solo lo cambia root, como en Linux:
 *      los archivos de la raiz y todo /BIN, /SYS, /APPS y /ETC. El usuario escribe en /HOME, /TMP, /VIDEOS... */
static int up_eq(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (x != y) return 0;
    }
    return 1;
}
static int sys_path(const char *sp)             /* 1 = es del sistema */
{
    const char *p = sp, *q;
    int n;
    while (*p && *p != ':') p++;
    if (*p == ':') p++;
    while (*p == '/') p++;
    for (q = p; *q && *q != '/'; q++) ;
    n = (int)(q - p);
    if (!*q) return 1;                          /* un archivo suelto en la raiz */
    return (n == 3 && (up_eq(p, "BIN", 3) || up_eq(p, "SYS", 3) || up_eq(p, "ETC", 3))) || (n == 4 && up_eq(p, "APPS", 4));
}
static int may_write(const char *sp) { return !cur->uid || !sys_path(sp); }
#include "pw.h"

static int secret_path(const char *sp)          /* la clave de sudo: ni leerla sin ser root */
{
    int l = (int)strlen(sp);
    return cur->uid && l >= 12 && up_eq(sp + l - 12, "/ETC/SUDO.PW", 12);
}

/* "/BIN/HOLA" no existe pero "/BIN/HOLA.ELF" si: para que ash (PATH=/BIN) encuentre los programas de BASIC-OS.
 * Si existe, le pega ".ELF" a sp (que tiene que tener lugar) y devuelve 2. */
static int elf_alias(char *sp, u64 *size)
{
    unsigned total = 0;
    char b[1];
    int l = (int)strlen(sp), i;
    for (i = l - 1; i >= 0 && sp[i] != '/' && sp[i] != ':'; i--) if (sp[i] == '.') return 0;
    if (l + 5 > 95) return 0;
    memcpy(sp + l, ".ELF", 5);
    if (fs_read(sp, b, 0, &total) >= 0) { *size = total; return 2; }
    sp[l] = 0;
    return 0;
}

/* que es la ruta: 1 carpeta, 2 archivo (*size), 0 no existe */
static u64 st_fecha;                            /* la de lo que acaba de ver stat_path (solo BOSFS las guarda) */
static int stat_path(char *sp, u64 *size)
{
    unsigned total = 0;
    char b[1];
    int r, l = (int)strlen(sp);
    if (l && (sp[l - 1] == ':' || sp[l - 1] == '/')) return fs_dir(sp, nocb) >= 0 ? 1 : 0;
    r = fs_read(sp, b, 0, &total);
    st_fecha = fs_fecha;                        /* (en una carpeta fs_read da error, pero la fecha si la leyo) */
    if (r >= 0) { *size = total; return 2; }
    if (fs_dir(sp, nocb) >= 0) return 1;
    st_fecha = 0;
    return elf_alias(sp, size);
}

/* struct stat de Linux x86-64 (144 bytes) */
static void put_stat(u64 va, u32 mode, u64 size, u64 ino)
{
    u64 *st = (u64 *)(unsigned long)va;
    int i;
    for (i = 0; i < 18; i++) st[i] = 0;
    st[0] = 1;                                  /* st_dev */
    st[1] = ino;                                /* st_ino */
    st[2] = 1;                                  /* st_nlink */
    ((u32 *)(unsigned long)va)[6] = mode;       /* st_mode */
    st[6] = size;                               /* st_size */
    st[7] = 4096;                               /* st_blksize */
    st[8] = (size + 511) / 512;                 /* st_blocks */
    st[9] = st[11] = st[13] = st_fecha ? st_fecha : epoch0;   /* sin fecha guardada: la hora en que arranco la sesion */
    st_fecha = 0;
}

/* getdents64: llena buf con entradas linux_dirent64 desde la posicion pos de la carpeta */
static struct { u64 buf, max, used; int skip, idx, full; } gd;
static void gd_cb(const char *name, unsigned size, int isdir)
{
    u64 l = strlen(name), rl = (19 + l + 1 + 7) & ~7ull;
    u8 *e;
    (void)size;
    if (gd.full || gd.idx++ < gd.skip) return;
    if (gd.used + rl > gd.max) { gd.full = 1; gd.idx--; return; }
    e = (u8 *)(unsigned long)(gd.buf + gd.used);
    memset(e, 0, (size_t)rl);
    *(u64 *)e = (u64)gd.idx + 1;                /* d_ino */
    *(u64 *)(e + 8) = (u64)gd.idx;              /* d_off */
    *(u16 *)(e + 16) = (u16)rl;
    e[18] = isdir ? 4 : 8;                      /* DT_DIR / DT_REG */
    memcpy(e + 19, name, (size_t)l);
    gd.used += rl;
}

static long do_open(u64 path, int flags)
{
    char sp[96];
    int fd, kfd, mode = flags & 3;
    u64 sz = 0;
    if (upath(path, sp, sizeof sp)) return -E_FAULT;
    if (secret_path(sp)) return -13;            /* EACCES */
    if (mode && !may_write(sp)) return -13;
    if (mode && (flags & 0x40)) mode = (flags & 0x400) ? (O_WR | O_APP) : (mode | O_NEW);
    for (fd = 0; fd < NFD && cur->fd[fd]; fd++) ;
    if (fd >= NFD) return -E_MFILE;
    if ((flags & 0x10000) || (!mode && stat_path(sp, &sz) == 1)) {      /* O_DIRECTORY o es carpeta: para getdents64 */
        int h;
        if (stat_path(sp, &sz) != 1) return -20;                      /* ENOTDIR */
        for (h = 0; h < NDIRH && dirs[h].used; h++) ;
        if (h >= NDIRH) return -E_MFILE;
        dirs[h].used = 1; dirs[h].pos = 0;
        memcpy(dirs[h].spec, sp, sizeof sp);
        cur->fd[fd] = F_DIR | h;
        return fd;
    }
    kfd = fd_open(sp, mode);
    if (kfd < 0) return kfd == FDERR_MANY ? -E_MFILE : kfd == FDERR_NOMEM ? -E_NOMEM : -E_NOENT;
    cur->fd[fd] = kfd + 1;
    kref[kfd] = 1;
    return fd;
}

static char xbuf[1024];
static char *xargv[32];

long sys_handler(struct sregs *r)
{
    long res = -E_NOSYS;
    u64 a = r->rdi, b = r->rsi, c = r->rdx;
    uctx = cur;
    __asm__ volatile("sti");
    switch (r->rax) {
    case 0: {                                   /* read */
        int v = a < NFD ? cur->fd[a] : 0;
        if (!v) { res = -E_BADF; break; }
        if (!uok(b, c, 1)) { res = -E_FAULT; break; }
        if ((v & ~0xFF) == F_PR) { res = do_read_pipe(&pipes[v & 0xFF], b, c); break; }
        if ((v & ~0xFF) == F_PW) { res = -E_BADF; break; }
        if ((v & ~0xFF) == F_SOCK) { res = sock_read(v & 0xFF, b, c, 0, 0); break; }
        if (v == F_CONS) {                      /* consola: por lineas; si no hay, el proceso espera y otro corre */
            if (cur->lbp < cur->lbn) { res = take_line(cur, (char *)(unsigned long)b, c); break; }
            cur->rbuf = b; cur->rlen = c;
            cur->state = P_READ;
            save_sregs(cur, r, r->rcx, 0);
            user_back(1);
        }
        res = fd_read(v - 1, (void *)(unsigned long)b, (int)c);
        break;
    }
    case 1: res = do_write((int)a, b, c); break;
    case 2: res = do_open(a, (int)b); break;
    case 3:
        if (a < NFD && cur->fd[a]) { res = fd_drop(cur->fd[a]) < 0 ? -5 : 0; cur->fd[a] = 0; }
        else res = -E_BADF;
        break;
    case 8:
        if (a < NFD && cur->fd[a] >= 1 && cur->fd[a] <= KFD) res = fd_seek(cur->fd[a] - 1, (int)b, (int)c);
        else res = a < NFD && cur->fd[a] ? -29 : -E_BADF;             /* ESPIPE en la consola y los tubos */
        break;
    case 22: case 293: {                        /* pipe / pipe2 */
        int k, f0, f1;
        if (!uok(a, 8, 1)) { res = -E_FAULT; break; }
        for (k = 0; k < NPIPE && pipes[k].used; k++) ;
        for (f0 = 0; f0 < NFD && cur->fd[f0]; f0++) ;
        for (f1 = f0 + 1; f1 < NFD && cur->fd[f1]; f1++) ;
        if (k >= NPIPE || f1 >= NFD) { res = -E_MFILE; break; }
        memset(&pipes[k], 0, sizeof pipes[k] - PIPESZ);
        pipes[k].used = 1; pipes[k].rd = 1; pipes[k].wr = 1;
        cur->fd[f0] = F_PR | k;
        cur->fd[f1] = F_PW | k;
        ((int *)(unsigned long)a)[0] = f0;
        ((int *)(unsigned long)a)[1] = f1;
        res = 0;
        break;
    }
    case 32: {                                  /* dup */
        int f;
        if (a >= NFD || !cur->fd[a]) { res = -E_BADF; break; }
        for (f = 0; f < NFD && cur->fd[f]; f++) ;
        if (f >= NFD) { res = -E_MFILE; break; }
        cur->fd[f] = cur->fd[a]; fd_ref(cur->fd[f]);
        res = f;
        break;
    }
    case 33: case 292:                          /* dup2 / dup3 */
        if (a >= NFD || b >= NFD || !cur->fd[a]) { res = -E_BADF; break; }
        if (a != b) {
            fd_ref(cur->fd[a]);
            if (cur->fd[b]) fd_drop(cur->fd[b]);
            cur->fd[b] = cur->fd[a];
        }
        res = (long)b;
        break;
    case 9: {                                   /* mmap: solo anonimo */
        u64 len = (b + 0xFFF) & ~0xFFFull, v, m;
        if (!(r->r10 & 0x20) || !len || len > 0x1000000) { res = -E_INVAL; break; }
        v = cur->mmap;
        if ((r->r10 & 0x10) && a >= UMMAP && a + len < USTACK - USTK_SZ) v = a;   /* MAP_FIXED */
        for (m = 0; m < len; m += 4096)
            if (mappage(cur, v + m, 1)) break;
        if (m < len) { res = -E_NOMEM; break; }
        if (v == cur->mmap) cur->mmap += len;
        res = (long)v;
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
    case 13: case 14:                           /* rt_sigaction / rt_sigprocmask: sin senales todavia (lo viejo = vacio) */
        if (c && uok(c, r->rax == 13 ? 32 : 8, 1)) memset((void *)(unsigned long)c, 0, r->rax == 13 ? 32 : 8);
        res = 0;
        break;

    case 20: {                                  /* writev */
        u64 i; long t = 0;
        if (!uok(b, c * 16, 0)) { res = -E_FAULT; break; }
        for (i = 0; i < c; i++) {
            const u64 *v = (const u64 *)(unsigned long)(b + i * 16);
            long w;
            if (!v[1]) continue;
            w = do_write((int)a, v[0], v[1]);
            if (w < 0) { if (!t) t = w; break; }
            t += w;
            if ((u64)w < v[1]) break;
        }
        res = t;
        break;
    }
    case 24:                                    /* sched_yield */
        save_sregs(cur, r, r->rcx, 0);
        user_back(1);
    case 35:                                    /* nanosleep: duerme sin gastar CPU; corren los demas */
        if (!uok(a, 16, 0)) { res = -E_FAULT; break; }
        cur->wake = irq_ticks + ((const u64 *)(unsigned long)a)[0] * 1000 + ((const u64 *)(unsigned long)a)[1] / 1000000;
        cur->state = P_SLEEP;
        save_sregs(cur, r, r->rcx, 0);
        user_back(1);
    case 39: case 186: res = cur->npa; break;   /* getpid / gettid: el NPA */
    case 218: res = cur->npa; break;            /* set_tid_address */
    case 110: res = cur->ppid; break;           /* getppid */
    case 102: case 104: case 107: case 108: res = cur->uid; break;     /* getuid, getgid, geteuid, getegid */
    case 56:                                    /* clone: solo como fork (flags = SIGCHLD) */
        if ((a & ~0xFFull) || b) break;
        /* fallthrough */
    case 57: {                                  /* fork */
        struct proc *q = proc_new(cur->npa);
        int i;
        if (!q) { res = -E_AGAIN; break; }
        if (new_space(q) || copy_space(cur, q)) { ram_api(RAM_FREE, q->bank, 0, 0); q->state = P_FREE; res = -E_NOMEM; break; }
        memcpy(q->name, cur->name, sizeof q->name);
        memcpy(q->drv, cur->drv, sizeof q->drv);
        memcpy(q->cwd, cur->cwd, sizeof q->cwd);
        memcpy(q->exe, cur->exe, sizeof q->exe);
        q->uid = cur->uid;
        q->brk = cur->brk;
        q->mmap = cur->mmap;
        q->fsbase = cur->fsbase;
        __asm__ volatile("fxsave64 (%0)" : : "r"(q->fx) : "memory");
        for (i = 0; i < NFD; i++) if ((q->fd[i] = cur->fd[i])) fd_ref(q->fd[i]);
        save_sregs(q, r, r->rcx, 0);            /* el hijo sale del fork con 0 */
        q->state = P_RUN;
        res = q->npa;
        break;
    }
    case 59: {                                  /* execve(path, argv, envp) */
        char path[96];
        int n = 0, k = 0, e;
        if (upath(a, path, sizeof path)) { res = -E_FAULT; break; }
        for (; b && n < 31; n++) {
            u64 s;
            int l;
            if (!uok(b + (u64)n * 8, 8, 0)) { res = -E_FAULT; break; }
            s = ((const u64 *)(unsigned long)b)[n];
            if (!s) break;
            if (ustr(s, xbuf + k, (int)sizeof xbuf - k)) { res = -E_FAULT; break; }
            xargv[n] = xbuf + k;
            for (l = 0; xbuf[k + l]; l++) ;
            k += l + 1;
            if (k >= (int)sizeof xbuf - 1) break;
        }
        if (res == -E_FAULT) break;
        if (!n) xargv[n++] = path;
        {   /* que exista y sea ELF antes de tirar el espacio viejo */
            const u8 *img = (const u8 *)(unsigned long)(cur->bank + STAGE_OFF);
            unsigned total = 0;
            int m = fs_read(path, (char *)(unsigned long)img, 64, &total);
            u64 sz;
            if (m < 0 && elf_alias(path, &sz) == 2) m = fs_read(path, (char *)(unsigned long)img, 64, &total);
            if (m < 0) { res = -E_NOENT; break; }
            if (m < 64 || !elf_ok(img, total) || total > STAGE_MAX) { res = -E_NOEXEC; break; }
        }
        e = exec_into(cur, path, n, xargv, 0);
        if (e) { release(cur, 127 << 8); user_back(2); }
        cur->lbn = cur->lbp = 0;
        user_back(1);                           /* el bucle lo vuelve a entrar con los registros nuevos */
    }
    case 60: case 231:                          /* exit / exit_group */
        release(cur, (int)((a & 0xFF) << 8));
        user_back(2);
    case 61: {                                  /* wait4(pid, *status, options, rusage) */
        int i, any = 0;
        for (i = 0; i < MAXP; i++) {
            struct proc *q = &P[i];
            if (q->ppid != cur->npa || q->state == P_FREE || q->state == P_DONE) continue;
            if ((long)a > 0 && q->npa != (int)a) continue;
            any = 1;
            if (q->state != P_ZOMBIE) continue;
            if (b) { if (!uok(b, 4, 1)) { res = -E_FAULT; goto out; } *(int *)(unsigned long)b = q->code; }
            q->state = P_DONE;
            res = q->npa;
            goto out;
        }
        if (!any) { res = -E_CHILD; break; }
        if (c & 1) { res = 0; break; }          /* WNOHANG */
        cur->state = P_WAIT;
        save_sregs(cur, r, r->rcx - 2, 61);     /* al despertar se repite el syscall */
        user_back(1);
    }
    case 62: {                                  /* kill(npa, senal) */
        struct proc *q = by_npa((int)a);
        if (!q || !live(q)) { res = -E_SRCH; break; }
        if (cur->uid && q->uid != cur->uid) { res = -1; break; }        /* EPERM: el proceso es de root */
        if (!b) { res = 0; break; }
        release(q, (int)(b & 0x7F));
        if (q == cur) user_back(2);
        res = 0;
        break;
    }
    case 79: {                                  /* getcwd */
        u64 l = strlen(cur->cwd) + 1;
        if (b < l) { res = -34; break; }        /* ERANGE */
        if (!uok(a, l, 1)) { res = -E_FAULT; break; }
        memcpy((void *)(unsigned long)a, cur->cwd, (size_t)l);
        res = (long)l;
        break;
    }
    case 158:                                   /* arch_prctl(ARCH_SET_FS) */
        if (a == 0x1002) { wrmsr(0xC0000100, b); cur->fsbase = b; res = 0; } else res = -E_INVAL;
        break;
    case 228:                                   /* clock_gettime */
        if (!uok(b, 16, 1)) { res = -E_FAULT; break; }
        {   /* CLOCK_REALTIME (0): la hora de verdad; los demas: desde el arranque */
            u64 t = a == 0 ? now_ms() : irq_ticks;
            ((u64 *)(unsigned long)b)[0] = t / 1000;
            ((u64 *)(unsigned long)b)[1] = (t % 1000) * 1000000;
        }
        res = 0;
        break;

    /* ---- compatibilidad con programas de Linux (musl, busybox) ---- */
    case 4: case 6: case 262: case 21: case 269: {   /* stat, lstat, newfstatat, access, faccessat */
        char sp[96];
        u64 sz = 0, pa = (r->rax == 262 || r->rax == 269) ? b : a, bufp = r->rax == 262 ? c : b;
        int k;
        if (r->rax == 262 && (r->r10 & 0x1000) && uok(pa, 1, 0) && !*(const char *)(unsigned long)pa) {   /* AT_EMPTY_PATH = fstat */
            r->rdi = a; r->rsi = c; r->rax = 5; res = sys_handler(r); goto out_nofix;
        }
        if (upath(pa, sp, sizeof sp)) { res = -E_FAULT; break; }
        k = stat_path(sp, &sz);
        if (!k) { res = -E_NOENT; break; }
        if (r->rax == 21 || r->rax == 269) { res = 0; break; }
        if (!uok(bufp, 144, 1)) { res = -E_FAULT; break; }
        put_stat(bufp, k == 1 ? 040755 : 0100755, k == 1 ? 4096 : sz, 2);
        res = 0;
        break;
    }
    case 5: {                                   /* fstat */
        int v = a < NFD ? cur->fd[a] : 0;
        if (!v) { res = -E_BADF; break; }
        if (!uok(b, 144, 1)) { res = -E_FAULT; break; }
        if (v == F_CONS) put_stat(b, 020620, 0, 3);
        else if ((v & ~0xFF) == F_PR || (v & ~0xFF) == F_PW) put_stat(b, 010600, 0, 4);
        else if ((v & ~0xFF) == F_DIR) put_stat(b, 040755, 4096, 5);
        else if ((v & ~0xFF) == F_SOCK) put_stat(b, 0140777, 0, 6);
        else {
            int p0 = fd_seek(v - 1, 0, 1), e = fd_seek(v - 1, 0, 2);
            fd_seek(v - 1, p0, 0);
            put_stat(b, 0100644, (u64)(e < 0 ? 0 : e), 6);
        }
        res = 0;
        break;
    }
    case 257: res = do_open(b, (int)c); break;  /* openat (la carpeta de referencia es la actual) */
    case 217: {                                 /* getdents64 */
        int v = a < NFD ? cur->fd[a] : 0;
        if ((v & ~0xFF) != F_DIR) { res = -20; break; }
        if (!uok(b, c, 1)) { res = -E_FAULT; break; }
        gd.buf = b; gd.max = c; gd.used = 0; gd.skip = dirs[v & 0xFF].pos; gd.idx = 0; gd.full = 0;
        if (fs_dir(dirs[v & 0xFF].spec, gd_cb) < 0) { res = -E_NOENT; break; }
        dirs[v & 0xFF].pos = gd.idx;
        res = gd.used ? (long)gd.used : (gd.full ? -E_INVAL : 0);
        break;
    }
    case 63: {                                  /* uname */
        #ifdef BOS_MINI
        static const char *const f[6] = { "BASIC-OS", "basic-os", "1.4", "BOS Kernel", "x86_64", "" };
#else
        static const char *const f[6] = { "BASIC-OS", "basic-os", "1.4", "BOS ring 3", "x86_64", "" };
#endif
        int i;
        if (!uok(a, 390, 1)) { res = -E_FAULT; break; }
        memset((void *)(unsigned long)a, 0, 390);
        for (i = 0; i < 6; i++) memcpy((char *)(unsigned long)a + i * 65, f[i], strlen(f[i]));
        res = 0;
        break;
    }
    case 72:                                    /* fcntl */
        if (a >= NFD || !cur->fd[a]) { res = -E_BADF; break; }
        if (b == 0 || b == 1030) {              /* F_DUPFD / F_DUPFD_CLOEXEC */
            int f;
            for (f = (int)c; f < NFD && cur->fd[f]; f++) ;
            if (f >= NFD) { res = -E_MFILE; break; }
            cur->fd[f] = cur->fd[a]; fd_ref(cur->fd[f]);
            res = f;
        } else if (b == 4 && sock_of(a)) {       /* F_SETFL: O_NONBLOCK en un socket */
            sock_of(a)->nonblock = (c & 04000) != 0;
            res = 0;
        } else res = b == 3 ? (2 | (sock_of(a) && sock_of(a)->nonblock ? 04000 : 0)) : 0;   /* F_GETFL: O_RDWR */
        break;
    case 16: {                                  /* ioctl: la consola se porta como una terminal */
        int v = a < NFD ? cur->fd[a] : 0;
        if (v != F_CONS) { res = -E_NOTTY; break; }
        if (b == 0x5401) {                      /* TCGETS */
            if (!uok(c, 60, 1)) { res = -E_FAULT; break; }
            memcpy((void *)(unsigned long)c, tio, 60);
            res = 0;
        } else if (b >= 0x5402 && b <= 0x5404) { /* TCSETS / TCSETSW / TCSETSF: ICANON apagado = tecla por tecla */
            if (!uok(c, 60, 0)) { res = -E_FAULT; break; }
            memcpy(tio, (const void *)(unsigned long)c, 60);
            res = 0;
        } else if (b == 0x5413) {               /* TIOCGWINSZ */
            if (!uok(c, 8, 1)) { res = -E_FAULT; break; }
            ((u16 *)(unsigned long)c)[0] = (u16)vga_rows();
            ((u16 *)(unsigned long)c)[1] = (u16)vga_cols();
            ((u16 *)(unsigned long)c)[2] = ((u16 *)(unsigned long)c)[3] = 0;
            res = 0;
        } else if (b == 0x540F) {               /* TIOCGPGRP */
            if (!uok(c, 4, 1)) { res = -E_FAULT; break; }
            *(int *)(unsigned long)c = cur->npa;
            res = 0;
        } else res = 0;                         /* TCSETS*, TIOCSPGRP...: aceptados sin hacer nada */
        break;
    }
    case 80: {                                  /* chdir */
        char sp[96];
        u64 sz;
        int i, k;
        if (upath(a, sp, sizeof sp)) { res = -E_FAULT; break; }
        if (stat_path(sp, &sz) != 1) { res = -E_NOENT; break; }
        for (k = 0; sp[k] && sp[k] != ':'; k++) ;
        if (sp[k] == ':') {
            for (i = 0; i <= k && i < 11; i++) cur->drv[i] = sp[i];
            cur->drv[i] = 0;
            k++;
        }
        for (i = 0; sp[k + i] && i < 63; i++) cur->cwd[i] = sp[k + i];
        if (!i) cur->cwd[i++] = '/';
        cur->cwd[i] = 0;
        res = 0;
        break;
    }
    case 83: case 258: case 84: case 87: case 263: {    /* mkdir, mkdirat, rmdir, unlink, unlinkat */
        char sp[96];
        u64 pa = (r->rax == 258 || r->rax == 263) ? b : a;
        if (upath(pa, sp, sizeof sp)) { res = -E_FAULT; break; }
        if (!may_write(sp)) { res = -13; break; }
        res = (r->rax == 83 || r->rax == 258) ? fs_mkdir(sp) : fs_remove(sp);
        res = res == 0 ? 0 : res == FS_EEXIST ? -17 : res == FS_ENOTEMPTY ? -39 : res == FS_EROFS ? -30 : -E_NOENT;
        break;
    }
    case 82: case 264: case 316: {              /* rename, renameat, renameat2 */
        char s1[96], s2[96];
        u64 p1 = r->rax == 82 ? a : b, p2 = r->rax == 82 ? b : r->r10;
        if (upath(p1, s1, sizeof s1) || upath(p2, s2, sizeof s2)) { res = -E_FAULT; break; }
        if (!may_write(s1) || !may_write(s2)) { res = -13; break; }
        res = fs_rename(s1, s2) ? -E_NOENT : 0;
        break;
    }
    case 89: case 267: res = -E_INVAL; break;   /* readlink: no hay enlaces */
    case 58: r->rax = 57; res = sys_handler(r); goto out_nofix;   /* vfork = fork */
    case 105: case 106: case 113: case 114: case 117: case 119:          /* setuid, setgid, setre*, setres*: solo root cambia */
        if (!cur->uid) { cur->uid = (int)a; res = 0; }
        else res = (int)a == cur->uid ? 0 : -1;                        /* EPERM */
        break;
    case 10: case 28: case 202: case 131: case 109: case 112:
        res = 0; break;                         /* mprotect, madvise, futex, sigaltstack, setuid... */
    case 111: case 121: case 124: res = cur->npa; break;      /* getpgrp, getpgid, getsid */
    case 97: case 302: {                        /* getrlimit / prlimit64: sin limites */
        u64 p = r->rax == 97 ? b : r->r10;
        if (p && uok(p, 16, 1)) ((u64 *)(unsigned long)p)[0] = ((u64 *)(unsigned long)p)[1] = ~0ull;
        res = 0;
        break;
    }
    case 96:                                    /* gettimeofday */
        if (a && uok(a, 16, 1)) { ((u64 *)(unsigned long)a)[0] = now_ms() / 1000; ((u64 *)(unsigned long)a)[1] = (now_ms() % 1000) * 1000; }
        res = 0;
        break;
    case 201:                                   /* time */
        res = (long)(now_ms() / 1000);
        if (a && uok(a, 8, 1)) *(u64 *)(unsigned long)a = (u64)res;
        break;
    case 318: {                                 /* getrandom */
        u64 i;
        if (!uok(a, b, 1)) { res = -E_FAULT; break; }
        for (i = 0; i < b; i++) ((u8 *)(unsigned long)a)[i] = (u8)(rdtsc() >> (i & 7)) ^ (u8)(i * 151);
        res = (long)b;
        break;
    }
    case 17: {                                  /* pread64 */
        int v = a < NFD ? cur->fd[a] : 0, p0;
        if (v < 1 || v > KFD) { res = -29; break; }
        if (!uok(b, c, 1)) { res = -E_FAULT; break; }
        p0 = fd_seek(v - 1, 0, 1);
        fd_seek(v - 1, (int)r->r10, 0);
        res = fd_read(v - 1, (void *)(unsigned long)b, (int)c);
        fd_seek(v - 1, p0, 0);
        break;
    }
    case 230:                                   /* clock_nanosleep: como nanosleep */
        r->rax = 35; r->rdi = c; res = sys_handler(r); goto out_nofix;
    case 7: case 271: case 23: case 270: {      /* poll, ppoll, select, pselect6 */
        long cnt = 0, tmo = -1;
        u64 i;
        if (r->rax == 7) tmo = (long)(int)c;
        else if (r->rax == 271) { if (c && uok(c, 16, 0)) tmo = (long)(((u64 *)(unsigned long)c)[0] * 1000 + ((u64 *)(unsigned long)c)[1] / 1000000); }
        else {
            u64 t = r->r8;
            if (t && uok(t, 16, 0)) tmo = (long)(((u64 *)(unsigned long)t)[0] * 1000 + ((u64 *)(unsigned long)t)[1] / (r->rax == 23 ? 1000 : 1000000));
        }
        if (r->rax == 7 || r->rax == 271) {
            if (b > 64 || !uok(a, b * 8, 1)) { res = -E_INVAL; break; }
            for (i = 0; i < b; i++) {
                int *pf = (int *)(unsigned long)(a + i * 8);
                short ev = (short)(pf[1] & 0xFFFF), re = 0;
                if ((ev & 1) && fd_ready(pf[0], 0)) re |= 1;            /* POLLIN */
                if ((ev & 4) && fd_ready(pf[0], 1)) re |= 4;            /* POLLOUT */
                if (pf[0] >= 0 && (pf[0] >= NFD || !cur->fd[pf[0]])) re |= 0x20;   /* POLLNVAL */
                pf[1] = (pf[1] & 0xFFFF) | ((int)(unsigned short)re << 16);
                cnt += re != 0;
            }
        } else {
            u64 nf = a > 64 ? 64 : a, rs = 0, ws = 0, *rp = 0, *wp = 0;
            if (b && uok(b, 8, 1)) rp = (u64 *)(unsigned long)b;
            if (c && uok(c, 8, 1)) wp = (u64 *)(unsigned long)c;
            for (i = 0; i < nf; i++) {
                if (rp && (*rp >> i & 1) && fd_ready((int)i, 0)) { rs |= 1ull << i; cnt++; }
                if (wp && (*wp >> i & 1) && fd_ready((int)i, 1)) { ws |= 1ull << i; cnt++; }
            }
            if (cnt || !tmo || (cur->polling && irq_ticks >= cur->pdead)) {
                if (rp) *rp = rs;
                if (wp) *wp = ws;
                if (r->r10 && uok(r->r10, 8, 1)) *(u64 *)(unsigned long)r->r10 = 0;
            }
        }
        if (cnt || !tmo) { cur->polling = 0; res = cnt; break; }
        if (!cur->polling) { cur->polling = 1; cur->pdead = tmo < 0 ? ~0ull : irq_ticks + (u64)tmo; }
        if (irq_ticks >= cur->pdead) { cur->polling = 0; res = 0; break; }
        cur->wake = irq_ticks + 5;              /* nada listo: dormir 5 ms y volver a mirar */
        if (cur->wake > cur->pdead) cur->wake = cur->pdead;
        cur->state = P_SLEEP;
        save_sregs(cur, r, r->rcx - 2, r->rax);
        user_back(1);
    }
    case 401: {                                 /* propio: sudo(clave) -> 0 y el proceso pasa a ser root
                                                 *   -13 = clave equivocada,  -11 = demasiados intentos, espera */
        char pw[64], salt[33], hash[65], plano[64], mio[65];
        int kind, bien = 0;
        if (irq_ticks < pw_until) { res = -11; break; }                /* castigo: ni se mira la clave */
        if (ustr(a, pw, sizeof pw)) { res = -E_FAULT; break; }
        salt[0] = hash[0] = plano[0] = 0;
        kind = pw_load(salt, hash, plano);
        if (kind == 1) {                                               /* formato nuevo: comparar hashes */
            pw_hash(salt, pw, mio);
            bien = pw_same(mio, hash, 64);
        } else {                                                       /* texto plano (archivo viejo) o de fabrica */
            const char *esperada = kind == 0 ? plano : "bos";
            int i;
            for (i = 0; pw[i] && pw[i] == esperada[i]; i++) ;
            bien = !pw[i] && !esperada[i];
        }
        if (!bien) {
            if (pw_fails < 20) pw_fails++;
            if (pw_fails >= 3)                                         /* 1s, 2s, 3s... hasta 30s */
                pw_until = irq_ticks + (u64)1000 * (pw_fails - 2 > 30 ? 30 : pw_fails - 2);
            res = -13;
            break;
        }
        pw_fails = 0;
        pw_until = 0;
        cur->uid = 0;
        if (kind != 1)                                                 /* era texto plano: pasarlo a hash ya */
            pw_store(pw);
        res = 0;
        break;
    }
    case 403: {                                 /* propio: cambiar la clave de sudo (solo root) */
        char pw[64];
        if (cur->uid) { res = -1; break; }
        if (ustr(a, pw, sizeof pw)) { res = -E_FAULT; break; }
        if (!pw[0]) { res = -1; break; }
        res = pw_store(pw);                     /* se guarda hasheada con una sal nueva */
        break;
    }
    case 402: {                                 /* propio: bajar(url, buf, cap, *status) por BN -> bytes del cuerpo */
        static struct bnraw br;
        static char url[256];
        extern char net_args[];
        u64 bank;
        long n;
        int i;
        if (ustr(a, url, sizeof url)) { res = -E_FAULT; break; }
        if (!uok(b, c, 1)) { res = -E_FAULT; break; }
        bank = ram_api(RAM_ALLOC, 0, 2, "BAJAR");
        if (!bank) { res = -E_NOMEM; break; }
        memset(&br, 0, sizeof br);
        br.magic = BNRAW_MAGIC; br.size = sizeof br;
        br.method = (u64)(unsigned long)"GET";
        br.url = (u64)(unsigned long)url;
        br.buf = bank; br.cap = 0x4000000u - 1;
        {   /* "@bnm raw 0x<direccion>" */
            const char *h = "@bnm raw 0x";
            u64 v = (u64)(unsigned long)&br;
            for (i = 0; h[i]; i++) net_args[i] = h[i];
            for (int sh = 60; sh >= 0; sh -= 4) net_args[i++] = "0123456789abcdef"[(v >> sh) & 15];
            net_args[i] = 0;
        }
        n = mod_exec("BN.APP", 0);
        if (br.nicbank) {                       /* apagar la tarjeta y devolver su banco */
            const char *h = "@bnm raw-close 0x";
            u64 v = (u64)(unsigned long)&br;
            for (i = 0; h[i]; i++) net_args[i] = h[i];
            for (int sh = 60; sh >= 0; sh -= 4) net_args[i++] = "0123456789abcdef"[(v >> sh) & 15];
            net_args[i] = 0;
            mod_exec("BN.APP", 0);
        }
        net_args[0] = 0;
        if (n < 0 || (br.err != BNRAW_OK && br.err != BNRAW_SMALL) || br.len < br.hdrlen) {
            ram_api(RAM_FREE, bank, 0, 0);
            res = br.err == BNRAW_NONIC ? -19 : br.err == BNRAW_NODHCP ? -101 : -5;   /* ENODEV / ENETUNREACH / EIO */
            break;
        }
        n = (long)(br.len - br.hdrlen);
        if ((u64)n > c) n = (long)c;
        memcpy((void *)(unsigned long)b, (const void *)(unsigned long)(bank + br.hdrlen), (size_t)n);
        if (r->r10 && uok(r->r10, 4, 1)) *(int *)(unsigned long)r->r10 = br.status;
        ram_api(RAM_FREE, bank, 0, 0);
        res = n;
        break;
    }
    /* ---------- sockets (ver socks arriba) ---------- */
    case 41: {                                  /* socket(dominio, tipo, protocolo) */
        int ty = (int)(b & 15), k;
        if (a == 10) { res = -97; break; }      /* AF_INET6: EAFNOSUPPORT (musl pasa a IPv4) */
        if (a != 1 && a != 2) { res = -97; break; }
        if (ty != 1 && !(a == 2 && ty == 2)) { res = -93; break; }   /* EPROTONOSUPPORT */
        if ((k = sock_new((int)a, ty)) < 0) { res = -E_MFILE; break; }
        if (a == 2 && ty == 2) socks[k].st = SK_INET;
        res = sock_fd(k, (b & 04000) != 0);
        break;
    }
    case 53: {                                  /* socketpair(AF_UNIX, SOCK_STREAM, 0, sv[2]) */
        int k0, k1, p0, p1, f0, f1;
        if (a != 1 || (b & 15) != 1) { res = -93; break; }
        if (!uok(r->r10, 8, 1)) { res = -E_FAULT; break; }
        for (f0 = 0; f0 < NFD && cur->fd[f0]; f0++) ;
        for (f1 = f0 + 1; f1 < NFD && cur->fd[f1]; f1++) ;
        if (f1 >= NFD) { res = -E_MFILE; break; }
        k0 = sock_new(1, 1); k1 = sock_new(1, 1); p0 = pipe_new(); p1 = pipe_new();
        if (k0 < 0 || k1 < 0 || p0 < 0 || p1 < 0) {
            if (k0 >= 0) socks[k0].used = 0;
            if (k1 >= 0) socks[k1].used = 0;
            if (p0 >= 0) pipes[p0].used = 0;
            if (p1 >= 0) pipes[p1].used = 0;
            res = -E_MFILE; break;
        }
        socks[k0].st = socks[k1].st = SK_CONN;
        socks[k0].pin = p0; socks[k0].pout = p1;
        socks[k1].pin = p1; socks[k1].pout = p0;
        socks[k0].nonblock = socks[k1].nonblock = (b & 04000) != 0;
        cur->fd[f0] = F_SOCK | k0; cur->fd[f1] = F_SOCK | k1;
        ((int *)(unsigned long)r->r10)[0] = f0;
        ((int *)(unsigned long)r->r10)[1] = f1;
        res = 0;
        break;
    }
    case 49: {                                  /* bind(fd, direccion, largo) */
        struct usock *k = sock_of(a);
        char nm[64];
        if (!k) { res = a < NFD && cur->fd[a] ? -88 : -E_BADF; break; }      /* ENOTSOCK */
        if (k->dom == 2) { res = 0; break; }    /* IPv4: el puerto local no importa (DNS de musl hace bind a 0) */
        if (un_name(b, c, nm)) { res = -E_INVAL; break; }
        if (un_find(nm) >= 0) { res = -98; break; }           /* EADDRINUSE */
        scopy_(k->name, nm, sizeof k->name);
        res = 0;
        break;
    }
    case 50: {                                  /* listen(fd, cola) */
        struct usock *k = sock_of(a);
        if (!k) { res = -88; break; }
        if (k->dom != 1 || !k->name[0] || k->st != SK_NEW) { res = -E_INVAL; break; }
        k->st = SK_LISTEN;
        res = 0;
        break;
    }
    case 43: case 288: {                        /* accept / accept4(fd, direccion, *largo, banderas) */
        struct usock *k = sock_of(a);
        int n, i;
        if (!k) { res = -88; break; }
        if (k->st != SK_LISTEN) { res = -E_INVAL; break; }
        if (!k->nq) { res = k->nonblock ? -E_AGAIN : BLOCK; break; }
        n = k->q[0];
        for (i = 1; i < k->nq; i++) k->q[i - 1] = k->q[i];
        k->nq--;
        if (b && c && uok(c, 4, 1) && *(u32 *)(unsigned long)c >= 2 && uok(b, 2, 1)) {
            *(u16 *)(unsigned long)b = 1;
            *(u32 *)(unsigned long)c = 2;
        }
        res = sock_fd(n, r->rax == 288 && (r->r10 & 04000));
        break;
    }
    case 42: {                                  /* connect(fd, direccion, largo) */
        struct usock *k = sock_of(a);
        if (!k) { res = -88; break; }
        if (k->dom == 2) {                      /* IPv4: se guarda; la conexion de verdad la hace el primer read */
            if (c < 8 || !uok(b, 8, 0) || *(const u16 *)(unsigned long)b != 2) { res = -E_INVAL; break; }
            if (k->type == 1 && k->st != SK_NEW) { res = -106; break; }      /* EISCONN */
            k->port = *(const u16 *)(unsigned long)(b + 2);
            k->ip = *(const u32 *)(unsigned long)(b + 4);
            if (k->type == 1) {
                k->st = SK_INET;
                if (ses_k < 0) { res = ses_abre(cur->fd[a] & 0xFF); break; }   /* conecta ya y se queda abierta */
            }
            res = 0;
            break;
        } else {
            char nm[64];
            int l, sv, p0, p1;
            if (k->st != SK_NEW) { res = -106; break; }
            if (un_name(b, c, nm)) { res = -E_INVAL; break; }
            if ((l = un_find(nm)) < 0) { res = -111; break; }              /* ECONNREFUSED */
            if (socks[l].nq >= 4) { res = k->nonblock ? -E_AGAIN : BLOCK; break; }
            sv = sock_new(1, 1); p0 = pipe_new(); p1 = p0 >= 0 ? pipe_new() : -1;
            if (sv < 0 || p0 < 0 || p1 < 0) {
                if (sv >= 0) socks[sv].used = 0;
                if (p0 >= 0) pipes[p0].used = 0;
                res = -105; break;              /* ENOBUFS */
            }
            socks[sv].st = SK_CONN; socks[sv].pin = p0; socks[sv].pout = p1;
            scopy_(socks[sv].name, nm, sizeof socks[sv].name);
            k->st = SK_CONN; k->pin = p1; k->pout = p0;
            socks[l].q[socks[l].nq++] = sv;
            wake_pipes();                       /* el que espera en accept */
            res = 0;
        }
        break;
    }
    case 44: {                                  /* sendto(fd, buf, n, banderas, a, largo) */
        struct usock *k = sock_of(a);
        if (!k) { res = a < NFD && cur->fd[a] ? do_write((int)a, b, c) : -E_BADF; break; }
        if (c && !uok(b, c, 0)) { res = -E_FAULT; break; }
        res = sock_write(cur->fd[a] & 0xFF, b, c, r->r8, r->r9);
        break;
    }
    case 45: {                                  /* recvfrom(fd, buf, n, banderas, a, *largo) */
        struct usock *k = sock_of(a);
        if (!k) { res = -88; break; }
        if (!uok(b, c, 1)) { res = -E_FAULT; break; }
        res = sock_read(cur->fd[a] & 0xFF, b, c, r->r8, r->r9);
        break;
    }
    case 46: case 47: {                         /* sendmsg / recvmsg(fd, msghdr, banderas): musl pide el DNS asi */
        static u8 kb[65536];                    /* se junta (o se reparte) aqui: un socket ve un solo buffer */
        struct usock *k = sock_of(a);
        u64 *mh = (u64 *)(unsigned long)b, iov, niov, i, tot = 0;
        if (!k) { res = -88; break; }
        if (!uok(b, 56, 1)) { res = -E_FAULT; break; }
        iov = mh[2]; niov = mh[3];              /* x86_64: name, namelen, iov, iovlen, control, controllen, flags */
        if (niov > 64 || (niov && !uok(iov, niov * 16, 0))) { res = -E_INVAL; break; }
        if (r->rax == 46) {
            for (i = 0; i < niov; i++) {
                u64 base = ((u64 *)(unsigned long)iov)[i * 2], len = ((u64 *)(unsigned long)iov)[i * 2 + 1];
                if (!len) continue;
                if (tot + len > sizeof kb || !uok(base, len, 0)) { res = -E_INVAL; goto msg_out; }
                memcpy(kb + tot, (const void *)(unsigned long)base, (size_t)len);
                tot += len;
            }
            res = sock_write(cur->fd[a] & 0xFF, (u64)(unsigned long)kb, tot, mh[0], mh[0] ? (u32)mh[1] : 0);
        } else {
            long n;
            u64 want = 0;
            for (i = 0; i < niov; i++) want += ((u64 *)(unsigned long)iov)[i * 2 + 1];
            if (want > sizeof kb) want = sizeof kb;
            n = sock_read(cur->fd[a] & 0xFF, (u64)(unsigned long)kb, want, mh[0], mh[0] ? b + 8 : 0);
            if (n < 0) { res = n; break; }
            for (i = 0; i < niov && tot < (u64)n; i++) {
                u64 base = ((u64 *)(unsigned long)iov)[i * 2], len = ((u64 *)(unsigned long)iov)[i * 2 + 1];
                if (len > (u64)n - tot) len = (u64)n - tot;
                if (!len) continue;
                if (!uok(base, len, 1)) { res = -E_FAULT; goto msg_out; }
                memcpy((void *)(unsigned long)base, kb + tot, (size_t)len);
                tot += len;
            }
            mh[5] = 0;                          /* sin datos de control */
            ((u32 *)(unsigned long)(b + 48))[0] = 0;   /* msg_flags */
            res = n;
        }
    msg_out:
        break;
    }
    case 48: {                                  /* shutdown(fd, como): 0 leer, 1 escribir, 2 los dos */
        struct usock *k = sock_of(a);
        if (!k) { res = -88; break; }
        if (k->dom == 1 && k->st == SK_CONN) {
            if (b != 1 && k->pin >= 0) { pipe_side(k->pin, 0); k->pin = -1; }
            if (b != 0 && k->pout >= 0) { pipe_side(k->pout, 1); k->pout = -1; }
            wake_pipes();
        }
        res = 0;                                /* TCP: el read hace la ida y vuelta igual */
        break;
    }
    case 51: case 52: {                         /* getsockname / getpeername */
        struct usock *k = sock_of(a);
        if (!k) { res = -88; break; }
        if (!b || !uok(c, 4, 1) || *(u32 *)(unsigned long)c < 2 || !uok(b, 2, 1)) { res = -E_INVAL; break; }
        if (k->dom == 2 && *(u32 *)(unsigned long)c >= 16 && uok(b, 16, 1)) {
            u8 *sa = (u8 *)(unsigned long)b;
            memset(sa, 0, 16); sa[0] = 2;
            if (r->rax == 52) { memcpy(sa + 2, &k->port, 2); memcpy(sa + 4, &k->ip, 4); }
            *(u32 *)(unsigned long)c = 16;
        } else {
            *(u16 *)(unsigned long)b = (u16)k->dom;
            *(u32 *)(unsigned long)c = 2;
        }
        res = 0;
        break;
    }
    case 54: res = sock_of(a) ? 0 : -88; break; /* setsockopt: se aceptan y no hacen nada */
    case 55:                                    /* getsockopt: SO_ERROR (y lo demas) = 0 */
        if (!sock_of(a)) { res = -88; break; }
        if (r->r10 && uok(r->r10, 4, 1)) *(int *)(unsigned long)r->r10 = (b == 1 && c == 3) ? (int)sock_of(a)->type : 0;
        if (r->r8 && uok(r->r8, 4, 1)) *(u32 *)(unsigned long)r->r8 = 4;
        res = 0;
        break;
    case 115: res = 0; break;                   /* getgroups: ningun grupo extra */
    /* ---------- servicios del kernel para el BASIC de anillo 3 (405-413) ----------
     * basic.c es EL MISMO archivo en los dos anillos: en anillo 0 llama a las funciones del kernel
     * (los plat_* de kernel.c) y en anillo 3 llama a estos syscalls desde user/basic3.c. El interprete
     * no se entera de donde corre, que es lo que permite tener los dos BASIC vivos a la vez.
     * Lo que NO se presta: PEEK/POKE (la memoria del kernel) y, sin ser root, cargar codigo de anillo 0.
     */
    case 405: {                                 /* graficos (ver "superficie" arriba y vga.c) */
        switch ((int)a) {
        case 0:                                 /* tamano: b = int[2] del usuario. 1 = hay modo grafico */
            if (!uok(b, 8, 1)) { res = -E_FAULT; break; }
            {
                int w = 0, h = 0;
                vga_gfx3_setup(g3mem, &w, &h);
                ((int *)(unsigned long)b)[0] = w;
                ((int *)(unsigned long)b)[1] = h;
                res = w > 0 && h > 0;
            }
            break;
        case 1: {                               /* mapear la superficie: devuelve la direccion del usuario */
            u64 bytes, v, m;
            if (!gfx3_alloc()) { res = -E_NOMEM; break; }
            bytes = ((u64)vga_gfx3_bytes() + 0xFFF) & ~0xFFFull;
            v = cur->mmap;
            for (m = 0; m < bytes; m += 4096) {
                u64 *e = pte(cur, v + m, 1);
                if (!e) break;
                *e = (((u64)(unsigned long)g3mem + m) & 0x000FFFFFFFFFF000ull) | 7;
            }
            if (m < bytes) { res = -E_NOMEM; break; }
            cur->mmap += bytes;
            res = (long)v;
            break;
        }
        case 2:                                 /* volcar a la pantalla el rectangulo b,c de r10 x r8 */
            vga_gfx3_blit((int)b, (int)c, (int)r->r10, (int)r->r8);
            res = 0;
            break;
        case 3:                                 /* borrar la superficie entera */
            if (g3mem) {
                memset(g3mem, 255, (size_t)g3w_ * (size_t)g3h_);
                vga_clear();
            }
            res = 0;
            break;
        default:
            res = -E_INVAL;
        }
        break;
    }
    case 406:                                   /* sonido: SOUND tipo, hz, arg, ms (1 = sono) */
        res = plat_sound((int)a, (int)b, (int)c, (int)r->r10);
        break;
    case 407:                                   /* esperar a que acaben las voces */
        plat_sndwait();
        res = 0;
        break;
    case 408:                                   /* entrada: 0/1/2 = raton x, y, botones; 3 = KEYDOWN(b) */
        res = a == 3 ? plat_keydown((int)b) : plat_mouse((int)a);
        break;
    case 409: {                                 /* lineas de LSPCI (0), RAM (1) y DRIVES (2): b = indice, c = buf[64]
                                                 * 64 bytes es el buffer MAS CHICO que usan los que llaman en
                                                 * basic.c (DRIVES y LSPCI): copiar mas le pisaba la pila al
                                                 * proceso de anillo 3 y lo mataba. Se copia solo la cadena. */
        char ln[96];
        int n;
        ln[0] = 0;
        n = a == 0 ? plat_pci_line((int)b, ln) : a == 1 ? plat_ram_line((int)b, ln) :
            a == 2 ? plat_drive_line((int)b, ln) : 0;
        ln[63] = 0;
        res = uput_str(c, ln) ? -E_FAULT : n;
        break;
    }
    case 410: {                                 /* pantalla: 0 = MONITOR(b), 1 = LETRA(b) */
        char arg[32];
        if (ustr(b, arg, sizeof arg)) { res = -E_FAULT; break; }
        res = a == 0 ? plat_monitor(arg) : a == 1 ? plat_font(arg) : -E_INVAL;
        break;
    }
    case 411: {                                 /* CD: 0 = toc(b, c), 1 = play(b), 2 = stop, 3 = eject, 4 = estado */
        char ln[96];
        switch ((int)a) {
        case 0:
            ln[0] = 0;
            res = plat_cd_toc((int)b, ln);
            ln[63] = 0;
            if (uput_str(c, ln)) res = -E_FAULT;
            break;
        case 1: res = plat_cd_play((int)b); break;
        case 2: plat_cd_stop(); res = 0; break;
        case 3: res = plat_cd_eject(); break;
        case 4: {
            int t = 0, sec = 0;
            if (!uok(c, 8, 1)) { res = -E_FAULT; break; }
            res = plat_cd_status(&t, &sec);
            ((int *)(unsigned long)c)[0] = t;
            ((int *)(unsigned long)c)[1] = sec;
            break;
        }
        default: res = -E_INVAL;
        }
        break;
    }
    case 412: {                                 /* sprites BMG: op a, b, c, r10 y la cadena r8 */
        char str[96];
        const char *sp = 0;
        if (r->r8) {
            if (ustr(r->r8, str, sizeof str)) { res = -E_FAULT; break; }
            sp = str;
        }
        res = plat_bmg((int)a, (int)b, (int)c, (int)r->r10, sp);
        break;
    }
    case 413: {                                 /* cargar codigo de ANILLO 0: modulo de /SYS (a=0) o .BIN (a=1).
                                                 * Solo root: esto mete codigo con todos los permisos dentro del
                                                 * kernel, igual que insmod en Linux. */
        char nm[80];
        int sv;
        if (cur->uid) { res = -E_PERM; break; }
        if (ustr(b, nm, sizeof nm)) { res = -E_FAULT; break; }
        sv = vga_vc_current();
        vga_vc_select(0);                       /* el modulo espera la pantalla del kernel */
        res = a == 0 ? plat_exec(nm) : plat_runbin(nm);
        if (sv) { vga_vc_select(1); gfx3_show(); }
        break;
    }
    case 414: {                                 /* propio: tema de color. a = n (o -1 para solo preguntar),
                                                 * b = buffer del nombre, c = su tamano */
        char nom[24];
        int tot = plat_tema((int)(long)a, nom, (int)sizeof nom);
        if (tot >= 0 && b) {
            int max = (int)(long)c;
            if (max > (int)sizeof nom) max = (int)sizeof nom;
            if (max > 0 && uput_str(b, nom)) { res = -E_FAULT; break; }
        }
        res = tot;
        break;
    }
    case 404:                                   /* propio: teclado (a = 0 ES, 1 LA, 2 US; -1 = solo preguntar) */
        if ((long)a >= 0 && a < KB_COUNT) kbd_set_layout((int)a);
        res = kbd_get_layout();
        break;
    case 280: case 132: case 235: {             /* utimensat, utime, utimes (touch): sin fechas, pero si permisos */
        char sp[96];
        u64 sz;
        u64 pa = r->rax == 280 ? b : a;
        if (!pa) { res = 0; break; }
        if (upath(pa, sp, sizeof sp)) { res = -E_FAULT; break; }
        if (!stat_path(sp, &sz)) { res = -E_NOENT; break; }       /* touch lo crea despues con open */
        res = may_write(sp) ? 0 : -13;
        break;
    }
    case 400: {                                 /* propio de BASIC-OS: npa_line(i, buf[96]) para "ps" */
        char ln[96];
        if (!uok(b, 96, 1)) { res = -E_FAULT; break; }
        res = npa_line((int)a, ln);
        if (res) memcpy((void *)(unsigned long)b, ln, strlen(ln) + 1);
        break;
    }
    }
out:
    if (0) {
out_nofix:
        return res;                             /* una llamada que se reenvio a otra: esa ya dejo rax */
    }
    if (res == BLOCK_T) {                       /* socket TCP sin nada: dormir 10 ms (corren los demas) y repetir */
        cur->wake = irq_ticks + 10;
        cur->state = P_SLEEP;
        save_sregs(cur, r, r->rcx - 2, r->rax);
        user_back(1);
    }
    if (res == BLOCK) {                         /* tubo lleno o vacio: esperar y repetir el syscall */
        cur->state = P_PIPE;
        save_sregs(cur, r, r->rcx - 2, r->rax);
        user_back(1);
    }
    if (cur) wrmsr(0xC0000100, cur->fsbase);   /* la BIOS (thunk.asm) recarga FS y le borra la base: la TLS del programa */
    r->rax = (u64)res;
    return res;
}

/* ---- fallos y reloj ---- */
static void hex_(char *o, u64 v)
{
    int i;
    for (i = 15; i >= 0; i--) { o[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; }
    o[16] = 0;
}

/* desde irq.c: excepcion en ring 3 (muere el proceso, no el sistema) */
void user_fault(u64 vec, u64 rip, u64 cr2, u64 err)
{
    char b[24], *o = b;
    int sig = 11;                               /* SIGSEGV */
    (void)err;
    if (!cur) return;
    if (vec == 0 || vec == 16 || vec == 19) sig = 8;         /* SIGFPE */
    else if (vec == 6) sig = 4;                              /* SIGILL */
    o = cat_(o, "\n[NPA "); o = itoa_(o, cur->npa); o = cat_(o, "] "); *o = 0;
    vga_puts(b);
    vga_puts(cur->name);
    vga_puts(sig == 11 ? ": FALLO DE SEGMENTACION" : sig == 8 ? ": ERROR ARITMETICO" : ": INSTRUCCION INVALIDA");
    vga_puts("  RIP "); hex_(b, rip); vga_puts(b);
    if (vec == 14) { vga_puts("  DIR "); hex_(b, cr2); vga_puts(b); }
    vga_puts("\n");
    release(cur, sig);
    user_back(2);
}

/* desde el reloj, con ring 3 interrumpido: cada 10 ms o si llego una tecla, el proceso deja la CPU y el bucle del
 * kernel atiende el teclado, el escritorio y elige el siguiente */
void user_tick(u64 *f)
{
    if (!cur) return;
    if (irq_ticks % 10 && !(inb(0x64) & 1)) return;
    memcpy(&cur->regs, f, sizeof cur->regs);
    user_back(1);
}

/* ---- el bucle del kernel ---- */
static void enter(struct proc *p)
{
    cur = p;
    uctx = p;
    __asm__ volatile("fxrstor64 (%0)" : : "r"(p->fx) : "memory");
    wrmsr(0xC0000100, p->fsbase);
    irq_set_rsp0(p->bank + KSTK);
    ksp_top = p->bank + KSTK;
    {   int d = bkl_drop();                  /* SMP: ring 3 corre sin el candado del kernel */
        user_go(&p->regs, p->cr3);
        smp_fix_gs();                       /* GS de este nucleo (el proceso pudo cambiarlo) */
        bkl_restore(d); }
    __asm__ volatile("fxsave64 (%0)" : : "r"(p->fx) : "memory");
    cur = 0;
}

/* el teclado de los procesos, como una terminal: lo escrito se ve y se arma por lineas aunque nadie este leyendo
 * todavia (se puede escribir por adelantado). Ctrl+C termina el programa en primer plano (todos menos la shell de
 * la sesion; si solo queda ella, a ella). Ctrl+D al principio de la linea = fin de archivo. */
static int root_npa;

static void ctrl_c(void)
{
    int i, others = 0;
    vga_puts("^C\n");
    linen = 0;
    line_ready = 0;
    for (i = 0; i < MAXP; i++) others += live(&P[i]) && P[i].npa != root_npa;
    for (i = 0; i < MAXP; i++)
        if (live(&P[i]) && (P[i].npa != root_npa || !others)) release(&P[i], 2);     /* SIGINT */
}

static void rq_put(const char *b, int n) { while (n-- > 0 && rqn < (int)sizeof rq) rq[rqn++] = (u8)*b++; }

static struct proc *reader(void)
{
    struct proc *rd = 0;
    int i;
    for (i = 0; i < MAXP; i++)
        if (P[i].state == P_READ && (!rd || P[i].npa < rd->npa)) rd = &P[i];
    return rd;
}

static void serve_console(void)
{
    struct proc *rd;
    int c;
    if (!(tio_lflag() & T_ICANON)) {            /* tecla por tecla (vi, la edicion de linea de ash, less) */
        linen = 0; line_ready = 0;
        while (rqn < (int)sizeof rq - 8 && (c = kbd_inkey()) != 0) {
            const char *seq = 0;
            char ch;
            if (c == 3 && (tio_lflag() & T_ISIG)) { rqn = 0; ctrl_c(); return; }
            if (c >= 'A' && c <= 'Z') c += 32;
            else if (c >= 'a' && c <= 'z') c -= 32;
            switch (c) {                        /* las flechas y demas: como las manda una terminal de Linux */
            case 145: seq = "\x1b[A"; break;  case 17: seq = "\x1b[B"; break;
            case 29:  seq = "\x1b[C"; break;  case 157: seq = "\x1b[D"; break;
            case 130: seq = "\x1b[H"; break;  case 131: seq = "\x1b[F"; break;
            case 132: seq = "\x1b[5~"; break; case 133: seq = "\x1b[6~"; break;
            case 134: seq = "\x1b[3~"; break;
            }
            if (seq) { rq_put(seq, (int)strlen(seq)); continue; }
            ch = c == '\b' ? 0x7F : c == '\r' ? '\n' : (char)c;
            rq_put(&ch, 1);
            if (tio_lflag() & T_ECHO) con_out((u8)ch);
        }
        if (rqn && (rd = reader()) != 0) {
            u64 n = rd->rlen < (u64)rqn ? rd->rlen : (u64)rqn;
            load_cr3(rd->cr3);
            memcpy((void *)(unsigned long)rd->rbuf, rq, (size_t)n);
            load_cr3(kcr3);
            memmove(rq, rq + n, (size_t)(rqn - (int)n));
            rqn -= (int)n;
            rd->regs.rax = n;
            rd->state = P_RUN;
        }
        return;
    }
    rqn = 0;
    while (!line_ready && (c = kbd_inkey()) != 0) {
        if (c == 3) { ctrl_c(); return; }
        if (c >= 'A' && c <= 'Z') c += 32;      /* en la terminal de Unix: minusculas normal, Shift o Bloq Mayus = mayusculas */
        else if (c >= 'a' && c <= 'z') c -= 32;
        if (c == '\n' || c == '\r') { vga_putc('\n'); line[linen++] = '\n'; line_ready = 1; break; }
        if (!(tio_lflag() & T_ECHO)) {          /* sin eco (claves): se guarda pero no se ve */
            if (c == '\b') { if (linen) linen--; }
            else if (((c >= 32 && c < 127) || c >= 160) && linen < 250) line[linen++] = (char)c;
            continue;
        }
        if (c == 4 && !linen) { line_ready = 2; break; }
        if (c == '\b') { if (linen) { linen--; vga_putc('\b'); } continue; }
        if (((c >= 32 && c < 127) || c >= 160) && linen < 250) { line[linen++] = (char)c; vga_putc((char)c); }
    }
    if (!line_ready || !(rd = reader())) return;
    if (line_ready == 2) rd->regs.rax = 0;
    else {
        memcpy(rd->lb, line, (size_t)linen);
        rd->lbn = linen; rd->lbp = 0;
        load_cr3(rd->cr3);
        rd->regs.rax = (u64)take_line(rd, (char *)(unsigned long)rd->rbuf, rd->rlen);
        load_cr3(kcr3);
    }
    linen = 0;
    line_ready = 0;
    rd->state = P_RUN;
}

int user_run(const char *spec, const char *args)
{
    struct proc *p;
    char tmp[200], *av[16], av0[40];
    const char *q = args ? args : "";
    int n = 0, i, l = 0, r;
    if (running) return -4;
    __asm__ volatile("mov %%cr3, %0" : "=r"(kcr3));
#ifdef BOS_MINI
    p = proc_new(1);                            /* BOS Kernel: init es hijo del kernel */
#else
    p = proc_new(2);
#endif
    if (!p) return -3;
    /* argv[0] = el nombre del programa, no la ruta entera, como en Unix. En minusculas porque los
     * programas que despachan por argv[0] (busybox y sus enlaces) lo comparan asi, y en BFS los
     * nombres van en mayusculas. Sin extension: BUSYBOX.ELF -> busybox. */
    {
        int b = 0, k;
        for (k = 0; spec[k]; k++)
            if (spec[k] == '/' || spec[k] == ':') b = k + 1;
        for (k = 0; spec[b + k] && k < (int)sizeof av0 - 1; k++) {
            char c = spec[b + k];
            av0[k] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        }
        av0[k] = 0;
        for (k = 0; av0[k]; k++)
            if (av0[k] == '.') { av0[k] = 0; break; }
        if (!av0[0]) { av0[0] = '?'; av0[1] = 0; }
    }
    av[n++] = av0;
    while (n < 15) {                            /* argumentos separados por espacios; "..." o '...' agrupan */
        int quo = 0;
        while (*q == ' ') q++;
        if (!*q) break;
        av[n++] = tmp + l;
        for (; *q && (quo || *q != ' ') && l < 198; q++) {
            if (*q == '"' || *q == '\'') quo ^= 1;
            else tmp[l++] = *q;
        }
        tmp[l++] = 0;
    }
    r = exec_into(p, spec, n, av, 1);
    if (r) {
        ram_api(RAM_FREE, p->bank, 0, 0);
        p->state = P_FREE;
        next_npa--;
        return r;
    }
    sys_setup();
    rtc_init();
    p->fd[0] = p->fd[1] = p->fd[2] = F_CONS;    /* entrada y salida: la consola */
    for (i = 0; spec[i] && spec[i] != ':' && i < 10; i++) p->drv[i] = spec[i];      /* la unidad del programa */
    if (spec[i] == ':') { p->drv[i] = ':'; p->drv[i + 1] = 0; } else memcpy(p->drv, "HD0.1:", 7);
    p->uid = 1000;                              /* los programas empiezan como el usuario bos; sudo los hace root */
    memcpy(p->cwd, "/HOME/BOS", 10);
    {   /* si no existe la carpeta de casa, en la raiz */
        char hs[24]; u64 hz;
        int k = 0;
        for (i = 0; p->drv[i]; i++) hs[k++] = p->drv[i];
        memcpy(hs + k, "/HOME/BOS", 10);
        if (stat_path(hs, &hz) != 1) { p->cwd[0] = '/'; p->cwd[1] = 0; }
    }
    p->state = P_RUN;
    root_npa = p->npa;
    tio_reset();
    rqn = 0; ans_st = 0; u8_need = 0;
    fg0 = vga_get_fg();
    bg0 = vga_get_bg();
    linen = 0;
    line_ready = 0;
    root_p = p;
    return sched_run();
}

/* El reparto de turnos. Devuelve 0 cuando ya no queda ningun proceso vivo, y 1 cuando se pidio volver al
 * BASIC de anillo 0 (F1): ahi NO se mata a nadie, los procesos se quedan como estan y se sigue con
 * user_resume(). Antes esto estaba dentro de user_run y solo salia cuando todos habian terminado, que es
 * por lo que el BASIC de anillo 0 se quedaba parado hasta que el de anillo 3 cerraba. */
static int sched_loop(void)
{
    int i;
    for (;;) {
        int alive = 0;
        struct proc *nx = 0;
        int esc_hit = kbd_esc();
#ifndef BOS_MINI
        if (kbd_vc_req() == 0)                  /* F1: al BASIC de anillo 0, sin matar nada */
            vc_leave = 1;
#else
        kbd_vc_req();                           /* BOS Kernel: no hay anillo 0 al que volver, F1 no hace nada */
#endif
        if (esc_hit && !(tio_lflag() & T_ICANON)) { char e = 0x1B; rq_put(&e, 1); }     /* en vi, ESC es una tecla */
        else if (esc_hit) {                     /* ESC: se terminan todos los procesos de ring 3 */
            vga_puts("\n[ESC] procesos detenidos\n");
            for (i = 0; i < MAXP; i++) if (live(&P[i])) release(&P[i], 2);
            for (i = 0; i < MAXP; i++) if (P[i].state == P_ZOMBIE) P[i].state = P_DONE;
            tio_reset();
        }
        serve_console();
        for (i = 0; i < MAXP; i++) {
            if (P[i].state == P_SLEEP && irq_ticks >= P[i].wake) P[i].state = P_RUN;
            alive += live(&P[i]);
        }
        if (!alive) break;
        for (i = 1; i <= MAXP; i++) {           /* turno rotativo */
            int k = (last + i) % MAXP;
            if (P[k].state == P_RUN) { nx = &P[k]; last = k; break; }
        }
        if (nx) enter(nx);
        else cpu_idle();
        if (vc_leave) {                         /* F1: devolver el mando al BASIC de anillo 0 */
            vc_leave = 0;
            return 1;
        }
    }
    return 0;
}

/* Arranca o retoma el reparto de turnos con la consola de anillo 3 delante. */
static int sched_run(void)
{
    int left;
    running = 1;
    suspended = 0;
    vc_leave = 0;
    if (!vc_inline) {
        vga_vc_open();
        vga_vc_select(1);
        gfx3_show();                            /* lo que el BASIC de anillo 3 tenia dibujado */
    }
    left = sched_loop();
    running = 0;
    if (left) {                                 /* pausa: siguen vivos, se vuelve con F2 */
        suspended = 1;
        if (!vc_inline) vga_vc_select(0);
        return 0;
    }
    if (!vc_inline) { gfx3_done(); vga_vc_select(0); }
    vc_inline = 0;
    vga_set_fg(fg0);
    vga_set_bg(bg0);
    vga_putc((char)146);                        /* sin inverso */
    if (root_p && root_p->state == P_DONE && root_p->code) {
        char m[64], *o = m;
        o = cat_(o, "[NPA "); o = itoa_(o, root_p->npa); o = cat_(o, "] "); o = cat_(o, root_p->name);
        o = cat_(o, (root_p->code & 0x7F) ? " termino por la senal " : " termino con codigo ");
        o = itoa_(o, (root_p->code & 0x7F) ? (root_p->code & 0x7F) : (root_p->code >> 8) & 0xFF);
        o = cat_(o, "\n"); *o = 0;
        vga_puts(m);
    }
    root_p = 0;
    return 0;
}

int user_suspended(void) { return suspended; }

/* lo llama el gancho del teclado (kernel.c) cuando F1 llega estando el anillo 3 delante */
void user_leave(void)
{
#ifndef BOS_MINI
    if (running)
        vc_leave = 1;
#endif
}

/* F2 desde el BASIC de anillo 0: devolverle el turno a los procesos que quedaron en pausa */
int user_resume(void)
{
    if (!suspended)
        return -1;
    return sched_run();
}

#else   /* 32 bits: sin ring 3 (v86 solo emula 32 bits, ahi no hay anillo 3 ni consola virtual) */
int user_run(const char *spec, const char *args) { (void)spec; (void)args; return -5; }
void user_inline(int on) { (void)on; }      /* 32 bits: no hay anillo 3 */
int user_suspended(void) { return 0; }
int user_resume(void) { return -5; }
void user_leave(void) {}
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
