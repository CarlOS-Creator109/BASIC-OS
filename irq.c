/* irq.c - interrupciones: IDT, excepciones con pantalla de error, reloj PIT a 1000 Hz y preempcion de tareas
 *
 * Hasta ahora todo se leia por sondeo y la CPU nunca descansaba (98% en el htop del anfitrion). Con esto:
 *   - una excepcion (division entre cero, fallo de pagina...) muestra que paso en vez de reiniciar la maquina;
 *   - el PIT da 1000 interrupciones por segundo: los bucles que esperan (teclado, K->sleep, el escritorio) hacen
 *     "hlt" y la CPU duerme hasta la siguiente;
 *   - cada 10 ms, si la tarea interrumpida esta corriendo codigo de un programa (direccion >= 0x9000000, nunca el
 *     kernel) y hay otra tarea lista, se le quita la CPU (multitarea preemptiva "con candado grande": el codigo del
 *     kernel nunca se interrumpe a medias, asi no hacen falta candados en todos lados).
 *
 * El reloj usa su propia pila (IST1 del TSS): asi no pisa la "zona roja" de 128 bytes que el codigo de gcc normal
 * (FFmpeg de MPLAY) usa debajo de rsp. Si hay cambio de tarea, el marco se copia a la pila de la tarea, debajo de
 * su zona roja, y desde ahi se cambia; al volver se hace iretq desde ahi.
 *
 * Las llamadas a la BIOS (bios.c) regresan el PIC, el PIT y la IVT a como los espera la BIOS y luego los vuelven
 * a poner (irq_bios_enter / irq_bios_leave). Solo en 64 bits; en 32 bits todo sigue por sondeo.
 */
#include "kernel.h"
#include "version.h"
#include "audio.h"
#include "kapi.h"

volatile u64 irq_ticks;
static int irq_on __attribute__((unused));

#ifdef __x86_64__

struct frame {                                  /* lo que dejan los stubs en la pila */
    u64 r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax;
    u64 rip, cs, rflags, rsp, ss;
};
struct xframe {
    u64 r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax;
    u64 vec, err, rip, cs, rflags, rsp, ss;
};

struct idt_e { u16 lo, sel; u8 ist, attr; u16 mid; u32 hi, zero; } __attribute__((packed));
struct tss { u32 r0; u64 rsp0, rsp1, rsp2, r1; u64 ist[7]; u64 r2; u16 r3, iomap; } __attribute__((packed));
struct dtr { u16 lim; u64 base; } __attribute__((packed));

static struct idt_e idt[256] __attribute__((aligned(16)));
static struct tss tss __attribute__((aligned(16)));
static u64 gdt[7] __attribute__((aligned(16)));
static u8 ist1[16384] __attribute__((aligned(16)));    /* sin usar: el reloj ya no lleva IST (ver set_gate 0x20) */
static u8 ist2[16384] __attribute__((aligned(16)));    /* excepciones (tambien si la pila se rompio) */

void user_fault(u64 vec, u64 rip, u64 cr2, u64 err);     /* user.c */
void user_tick(u64 *f);
static u8 ist3[1024] __attribute__((aligned(16)));      /* trampolin de las IRQ: solo unas instrucciones, sin interrupciones */
u64 irq_rsp0;                                            /* copia de tss.rsp0 para el trampolin (asm) */
void irq_set_rsp0(u64 v) { tss.rsp0 = v; irq_rsp0 = v; }  /* pila del kernel para las interrupciones que llegan de ring 3 */

/* ---- stubs ---- */
volatile u32 nmi_alto;                          /* 1 = Purple Display: el NMI para a quien lo recibe (nmi_entry) */
extern void irq0_entry(void), irq_other_m(void), irq_other_s(void), irq_spurious(void), nmi_entry(void);
extern void irq0_tramp(void), irq_other_m_tramp(void), irq_other_s_tramp(void), irq_spurious_tramp(void);
extern void irq_wake_tramp(void), irq_ap_timer_tramp(void);
#define EXC_DECL(n) extern void exc##n(void);
EXC_DECL(0) EXC_DECL(1) EXC_DECL(3) EXC_DECL(4) EXC_DECL(5) EXC_DECL(6) EXC_DECL(7) EXC_DECL(8) EXC_DECL(9)
EXC_DECL(10) EXC_DECL(11) EXC_DECL(12) EXC_DECL(13) EXC_DECL(14) EXC_DECL(16) EXC_DECL(17) EXC_DECL(18) EXC_DECL(19)
EXC_DECL(20) EXC_DECL(21)

__asm__(
    ".text\n"
    ".macro PUSHALL\n push %rax\n push %rbx\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %rbp\n"
    " push %r8\n push %r9\n push %r10\n push %r11\n push %r12\n push %r13\n push %r14\n push %r15\n.endm\n"
    ".macro POPALL\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %r11\n pop %r10\n pop %r9\n pop %r8\n"
    " pop %rbp\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n pop %rbx\n pop %rax\n.endm\n"
    /* excepciones: sin codigo de error se mete un 0, luego el numero */
    ".macro EXC n, err\n.globl exc\\n\nexc\\n:\n .if \\err == 0\n push $0\n .endif\n push $\\n\n jmp exc_common\n.endm\n"
    "EXC 0,0\nEXC 1,0\nEXC 3,0\nEXC 4,0\nEXC 5,0\nEXC 6,0\nEXC 7,0\nEXC 8,1\nEXC 9,0\nEXC 10,1\nEXC 11,1\n"
    "EXC 12,1\nEXC 13,1\nEXC 14,1\nEXC 16,0\nEXC 17,1\nEXC 18,0\nEXC 19,0\nEXC 20,0\nEXC 21,1\n"
    "exc_common:\n PUSHALL\n mov %rsp, %rdi\n and $-16, %rsp\n cld\n call exc_handler\n"
    "1: cli\n hlt\n jmp 1b\n"
    /* NMI: se ignora, salvo que otro nucleo este en la Purple Display (nmi_alto): entonces este se queda parado */
    ".globl nmi_entry\nnmi_entry:\n cmpl $0, nmi_alto(%rip)\n je 1f\n2: cli\n hlt\n jmp 2b\n1: iretq\n"
    /* reloj (IRQ0) */
    ".globl irq0_entry\nirq0_entry:\n PUSHALL\n mov %rsp, %rdi\n mov %rsp, %rbx\n and $-16, %rsp\n cld\n"
    " call irq0_handler\n mov %rbx, %rsp\n test %rax, %rax\n jz 2f\n"
    " mov %rsp, %rsi\n mov %rax, %rdi\n mov $20, %ecx\n rep movsq\n mov %rax, %rsp\n call irq_switch\n"
    "2: POPALL\n iretq\n"
    /* otras IRQ (estan enmascaradas; por si acaso) */
    ".globl irq_other_m\nirq_other_m:\n push %rax\n mov $0x20, %al\n outb %al, $0x20\n pop %rax\n iretq\n"
    ".globl irq_other_s\nirq_other_s:\n push %rax\n mov $0x20, %al\n outb %al, $0xA0\n outb %al, $0x20\n pop %rax\n iretq\n"
    ".globl irq_spurious\nirq_spurious:\n iretq\n"
    /* SMP (smp.c): aviso de trabajo a otro nucleo -> solo EOI; temporizador del LAPIC de un AP -> como el reloj */
    ".globl irq_wake\nirq_wake:\n push %rax\n mov lapic_eoi_reg(%rip), %rax\n movl $0, (%rax)\n pop %rax\n iretq\n"
    ".globl irq_ap_timer\nirq_ap_timer:\n PUSHALL\n mov %rsp, %rdi\n mov %rsp, %rbx\n and $-16, %rsp\n cld\n"
    " call ap_timer_handler\n mov %rbx, %rsp\n test %rax, %rax\n jz 3f\n"
    " mov %rsp, %rsi\n mov %rax, %rdi\n mov $20, %ecx\n rep movsq\n mov %rax, %rsp\n call irq_switch\n"
    "3: POPALL\n iretq\n"
    /* ---- TRAMPOLIN (zona roja) ----
     * MPLAY, NetSurf, Ruby... traen codigo de gcc normal (FFmpeg, dav1d, musl, mruby) que usa la "zona roja": los 128
     * bytes DEBAJO de rsp, sin moverlo. Esos programas corren en el anillo 0, y en el anillo 0 el procesador deja el
     * marco de una interrupcion justo debajo de rsp: cada tic del reloj les machacaba variables locales (dav1d se caia
     * escribiendo en direcciones locas, FFmpeg fallaba "a veces"). Ahora las IRQ entran por una pila IST pequena, y con
     * las interrupciones todavia apagadas el trampolin copia el marco 128 bytes MAS ABAJO de rsp (o a tss.rsp0 si
     * venian del anillo 3, como hace el procesador) y sigue en el manejador de siempre, ya fuera de la IST: asi
     * nadie anida sobre la IST (el problema que tenia ponerle IST al reloj) y la zona roja queda intacta. */
    ".macro TRAMP name, dest\n.globl \\name\n\\name:\n"
    " push %rbx\n push %rax\n"                       /* 0 rax, 8 rbx, 16 rip, 24 cs, 32 rflags, 40 rsp, 48 ss */
    " testb $3, 24(%rsp)\n jnz 1f\n"
    " mov 40(%rsp), %rax\n sub $128, %rax\n and $-16, %rax\n jmp 2f\n"
    "1: mov irq_rsp0(%rip), %rax\n"
    "2: sub $56, %rax\n"
    " mov 48(%rsp), %rbx\n mov %rbx, 48(%rax)\n mov 40(%rsp), %rbx\n mov %rbx, 40(%rax)\n"
    " mov 32(%rsp), %rbx\n mov %rbx, 32(%rax)\n mov 24(%rsp), %rbx\n mov %rbx, 24(%rax)\n"
    " mov 16(%rsp), %rbx\n mov %rbx, 16(%rax)\n mov 8(%rsp), %rbx\n mov %rbx, 8(%rax)\n"
    " mov 0(%rsp), %rbx\n mov %rbx, 0(%rax)\n"
    " mov %rax, %rsp\n pop %rax\n pop %rbx\n jmp \\dest\n.endm\n"
    "TRAMP irq0_tramp, irq0_entry\n"
    "TRAMP irq_other_m_tramp, irq_other_m\n"
    "TRAMP irq_other_s_tramp, irq_other_s\n"
    "TRAMP irq_spurious_tramp, irq_spurious\n"
    "TRAMP irq_wake_tramp, irq_wake\n"
    "TRAMP irq_ap_timer_tramp, irq_ap_timer\n");

static void set_gate(int v, void (*fn)(void), int ist)
{
    u64 a = (u64)(unsigned long)fn;
    idt[v].lo = (u16)a;
    idt[v].sel = 0x08;
    idt[v].ist = (u8)ist;
    idt[v].attr = 0x8E;                         /* presente, puerta de interrupcion de 64 bits */
    idt[v].mid = (u16)(a >> 16);
    idt[v].hi = (u32)(a >> 32);
    idt[v].zero = 0;
}

/* ---- pantalla de error ---- */
static void hex(char *o, u64 v)
{
    int i;
    for (i = 15; i >= 0; i--) { o[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; }
    o[16] = 0;
}

/* ---- Purple Display (0008): la pantalla de error del kernel. Ver docs/PURPLE-DISPLAY.md ---- */
static void serie_c(char c)                     /* COM1 (0x3F8), por si alguien escucha (QEMU: -serial stdio) */
{
    int i;
    for (i = 0; i < 100000 && !(inb(0x3FD) & 0x20); i++) ;
    outb(0x3F8, (u8)c);
}
void panico_puts(const char *t)
{
    static int hay = -1;
    if (hay < 0) {
        hay = inb(0x3FD) != 0xFF;               /* 0xFF = no hay puerto */
        if (hay) {                              /* 115200 8N1 */
            outb(0x3F9, 0); outb(0x3FB, 0x80); outb(0x3F8, 1); outb(0x3F9, 0); outb(0x3FB, 3); outb(0x3FA, 0xC7); outb(0x3FC, 3);
        }
    }
    vga_puts(t);
    for (; hay && *t; t++) { if (*t == '\n') serie_c('\r'); serie_c(*t); }
}
static void p_hex(const char *nom, u64 v) { char b[20]; panico_puts(nom); hex(b, v); panico_puts(b); }

static void panico_tecla(void) __attribute__((noreturn));
static void panico_tecla(void)                  /* espera una tecla (no el raton) y reinicia */
{
    int i;
    for (i = 0; i < 2000000; i++) { if (inb(0x64) & 1) inb(0x60); }    /* vaciar lo que habia */
    for (;;) {
        u8 st = inb(0x64), d;
        if (!(st & 1)) continue;
        d = inb(0x60);
        if (!(st & 0x20) && !(d & 0x80) && d != 0xE0)
            break;
    }
    outb(0x64, 0xFE);                           /* reinicio por el controlador del teclado */
    for (;;) __asm__ volatile("cli; hlt");
}

/* de quien es la direccion: nombre en nb (hasta 16) y la direccion "de enlace" para addr2line en *link (0 = no aplica) */
static void panico_quien(u64 rip, char *nb, u64 *link)
{
    const char *who = 0;
    int k = 0;
    *link = 0;
    if (rip >= 0x9000000ull && rip < 0xB000000ull) {
        /* zona fija: el que tiene ventana abierta (sys/binwin.h, lo anota PKG o el escritorio) o el ultimo de RUNBIN */
        const volatile u32 *bw = (const volatile u32 *)0xB2F0000ul;
        who = "PROGRAMA DE LA TIENDA";
        if (ram_api(3 /* RAM_INFO */, 0, 3, 0) > 0xB2F1000ull && bw[0] == 0x4E494257u && bw[1] == ~0x4E494257u)
            who = (const char *)(unsigned long)(0xB2F0000ul + 8);
        else if (g_tienda[0])
            who = g_tienda;
        *link = rip;
    } else if (rip >= 0xB000000ull && rip < 0x80000000ull) {
        u64 st = 0;
        who = ram_owner(rip, &st);
        if (who && *who) *link = rip - st + 0x9000000ull;
    } else if (rip >= 0x300000ull && rip < 0x9000000ull) who = "MODULO DE /SYS";
    else if (rip >= 0x10000ull && rip < 0x300000ull) who = "KERNEL";
    if (!who || !*who) who = "?";
    for (; k < 23 && who[k] >= ' ' && who[k] < 127; k++) nb[k] = who[k];
    nb[k] = 0;
}

void exc_handler(struct xframe *f)
{
    static const struct { u8 v; const char *corto, *que; } ex[] = {
        { 0, "#DE", "SE DIVIDIO ENTRE CERO" }, { 1, "#DB", "PARADA DE DEPURACION" },
        { 3, "#BP", "PUNTO DE PARADA" }, { 4, "#OF", "DESBORDAMIENTO" }, { 5, "#BR", "INDICE FUERA DE RANGO" },
        { 6, "#UD", "INSTRUCCION QUE ESTE PROCESADOR NO CONOCE" }, { 7, "#NM", "SE USO LA FPU Y NO ESTA LISTA" },
        { 8, "#DF", "FALLO DOBLE: FALLO HASTA EL MANEJO DEL ERROR" }, { 10, "#TS", "TSS INVALIDO" },
        { 11, "#NP", "SEGMENTO AUSENTE" }, { 12, "#SS", "FALLO DE LA PILA" }, { 13, "#GP", "OPERACION NO PERMITIDA" },
        { 14, "#PF", "SE USO MEMORIA QUE NO EXISTE O NO ES SUYA" }, { 16, "#MF", "ERROR DE LA FPU" },
        { 17, "#AC", "DIRECCION MAL ALINEADA" }, { 18, "#MC", "FALLO DEL PROCESADOR O DE LA MEMORIA" },
        { 19, "#XM", "ERROR DE CALCULO SSE" } };
    static volatile int panico;
    const char *corto = "?", *que = "ERROR DESCONOCIDO";
    char b[24];
    u64 cr2, link;
    int i;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    if ((f->cs & 3) == 3)
        user_fault(f->vec, f->rip, cr2, f->err);    /* un programa de ring 3 fallo: muere el, no el sistema */
    if (__atomic_exchange_n(&panico, 1, __ATOMIC_SEQ_CST))
        panico_tecla();                         /* fallo la propia pantalla (u otro nucleo a la vez): no borrar lo que ya salio */
    nmi_alto = 1;
    smp_panico();
    for (i = 0; i < (int)(sizeof ex / sizeof ex[0]); i++)
        if (ex[i].v == f->vec) { corto = ex[i].corto; que = ex[i].que; }

    vga_panico();
    panico_puts("\n ?SYSTEM ERROR\n NOT READY.\n\n ");
    panico_puts(que);
    panico_puts("\n EXCEPCION ");
    b[0] = (char)('0' + f->vec / 10 % 10); b[1] = (char)('0' + f->vec % 10); b[2] = 0;
    panico_puts(b[0] == '0' ? b + 1 : b);
    panico_puts(" ("); panico_puts(corto); panico_puts(")");
    if (f->vec == 14) {
        p_hex("   DIRECCION ", cr2);
        panico_puts(f->err & 16 ? "  (AL EJECUTAR)" : f->err & 2 ? "  (AL ESCRIBIR)" : "  (AL LEER)");
    } else if (f->err) p_hex("   CODIGO ", f->err);
    panico_puts("\n\n VERSION   BASIC-OS " PCB_NOMBRE " (64-BIT)\n PROGRAMA  ");
    panico_quien(f->rip, b, &link);
    panico_puts(b);
    if (link) p_hex("   (PARA addr2line: ", link), panico_puts(")");
    fb_flush();
    vgpu_flush_now();                           /* que lo de arriba ya se vea, por si lo que sigue tambien falla */
    perf_panico(f->rip, f->rsp);
    panico_puts("\n\n REGISTROS");
    p_hex("\n RIP ", f->rip); p_hex("  RSP ", f->rsp); p_hex("  RBP ", f->rbp);
    p_hex("\n RAX ", f->rax); p_hex("  RBX ", f->rbx); p_hex("  RCX ", f->rcx);
    p_hex("\n RDX ", f->rdx); p_hex("  RSI ", f->rsi); p_hex("  RDI ", f->rdi);
    p_hex("\n R8  ", f->r8);  p_hex("  R9  ", f->r9);  p_hex("  R10 ", f->r10);
    p_hex("\n R11 ", f->r11); p_hex("  R12 ", f->r12); p_hex("  R13 ", f->r13);
    p_hex("\n R14 ", f->r14); p_hex("  R15 ", f->r15);
    vgpu_flush_now();
    if (f->rsp >= 0x1000 && f->rsp < 0x3FFFFFC0ull && !(f->rsp & 7)) {     /* lo de arriba de la pila */
        const u64 *st = (const u64 *)(unsigned long)f->rsp;
        p_hex("\n PILA ", st[0]); p_hex(" ", st[1]); p_hex(" ", st[2]);
        /* Si parece un marco de IRET a ring 3 (CS = 0x23), enseñarlo entero: sin SS y RSP no se puede saber por que
         * fallo el iretq. */
        if (st[1] == 0x23) {
            p_hex("\n IRET RIP ", st[0]); p_hex("  FLAGS ", st[2]); p_hex("  RSP ", st[3]); p_hex("  SS ", st[4]);
            panico_puts(st[4] == 0x1B ? " (BIEN)" : " <<< MAL: DEBERIA SER 1B");
        }
    }
    panico_puts("\n\n TOMALE UNA FOTO Y MANDALA CON LO QUE ESTABAS HACIENDO.\n PULSA UNA TECLA PARA REINICIAR\n");
    vgpu_flush_now();                           /* con virtio-gpu la pantalla solo cambia si se la mandamos a QEMU */
    panico_tecla();
}

/* ---- PIC y PIT ---- */
static u8 bios_mask1, bios_mask2;

static void pic_remap(u8 m, u8 s)
{
    outb(0x20, 0x11); outb(0xA0, 0x11);
    outb(0x21, m); outb(0xA1, s);
    outb(0x21, 0x04); outb(0xA1, 0x02);
    outb(0x21, 0x01); outb(0xA1, 0x01);
}
static void pit_rate(unsigned div)              /* canal 0, modo 2 */
{
    outb(0x43, 0x34);
    outb(0x40, (u8)div);
    outb(0x40, (u8)(div >> 8));
}
#define PIT_DIV 1193                            /* 1193182 / 1193 = 1000.15 Hz */

/* la BIOS (thunk.asm) deja puesta su GDT chica: sin los selectores de usuario ni el TSS, y sysret fallaria */
static void load_gdt(void)
{
    struct dtr d;
    d.lim = sizeof gdt - 1;
    d.base = (u64)(unsigned long)gdt;
    __asm__ volatile("lgdt %0" : : "m"(d));
}

static void irq_kernel_mode(void)
{
    struct dtr d;
    load_gdt();
    pic_remap(0x20, 0x28);
    outb(0x21, 0xFE);                           /* solo IRQ0 (el reloj) */
    outb(0xA1, 0xFF);
    pit_rate(PIT_DIV);
    d.lim = sizeof idt - 1;
    d.base = (u64)(unsigned long)idt;
    __asm__ volatile("lidt %0" : : "m"(d));
}

static void irq_bios_mode(void)
{
    struct dtr d;
    d.lim = 0x3FF;
    d.base = 0;
    __asm__ volatile("lidt %0" : : "m"(d));
    pit_rate(0);                                /* 65536: los 18.2 Hz de siempre */
    pic_remap(0x08, 0x70);
    outb(0x21, bios_mask1);
    outb(0xA1, bios_mask2);
}

static u64 irq_save_off(void)
{
    u64 fl;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(fl) : : "memory");
    return fl;
}

/* alrededor de cada llamada a la BIOS (bios.c). Mientras la BIOS trabaja el reloj de 1000 Hz no corre: se mide
 * cuanto tardo con el PIT a 18.2 Hz (contador de la BIOS en 0x46C + lo que bajo el canal 0) y se suma a irq_ticks,
 * para que K->ms() no se atrase con cada lectura del disco. */
static u32 bios_t0;
static u32 bda_ticks(void) { u32 v; __asm__ volatile("movl 0x46C, %0" : "=r"(v)); return v; }
static u64 bios_rem;
u64 irq_bios_enter(void)
{
    u64 fl;
    if (!irq_on) return 0;
    fl = irq_save_off();
    irq_bios_mode();
    bios_t0 = bda_ticks();
    return fl | 1;
}
void irq_bios_leave(u64 st)
{
    u32 c, t1;
    u64 counts;
    if (!st) return;
    __asm__ volatile("cli");
    outb(0x43, 0x00);                           /* congelar la cuenta del canal 0 */
    c = inb(0x40);
    c |= (u32)inb(0x40) << 8;
    t1 = bda_ticks();
    counts = (u64)(t1 - bios_t0) * 65536ull + (c ? 65536u - c : 0) + bios_rem;
    irq_ticks += counts / 1193;                 /* 1193 cuentas = 1 ms */
    perf_bios(counts / 1193);                   /* PERFIL: ese tiempo se fue en la BIOS */
    bios_rem = counts % 1193;
    irq_kernel_mode();
    smp_fix_gs();                               /* la BIOS recargo GS: otra vez la del nucleo 0 */
    if (st & 0x200) __asm__ volatile("sti");
}

/* antes de pasarle la maquina a Linux (BASHTERM, Tiny Core) */
void irq_shutdown(void)
{
    if (!irq_on) return;
    __asm__ volatile("cli");
    irq_bios_mode();
    irq_on = 0;
}

/* ---- reloj ---- */
#define SLICE 10                                /* ms por turno */
u64 irq0_handler(struct frame *f)
{
    irq_ticks++;
    perf_tick(f->rip, f->cs, 0);
    outb(0x20, 0x20);
    if (smp_mode_now() == SMP_TODO) {
        /* SMP: lo de abajo es codigo del kernel. Si el candado lo tiene otro nucleo, este tic se salta (el contador
         * de ms ya avanzo); esperar aqui con las interrupciones apagadas podria trabar al otro. */
        u64 r = 0;
        if (!bkl_try())
            return 0;
        if (!(irq_ticks & 1))
            audio_irq();
        vgpu_tick();
        if ((f->cs & 3) == 3)
            user_tick((u64 *)f);
        if (irq_ticks % SLICE == 0 && f->cs == 0x08 && f->rip >= 0x9000000ull && task_others_ready())
            r = ((f->rsp - 128) & ~15ull) - sizeof(struct frame);
        if (!r)
            bkl_leave();                    /* si hay cambio, irq_switch lo suelta al volver */
        return r;
    }
    if (!(irq_ticks & 1))
        audio_irq();                            /* el sonido no depende del bucle del programa */
    vgpu_tick();                                /* virtio-gpu: manda la imagen a QEMU ~40 veces por segundo */
    if ((f->cs & 3) == 3)
        user_tick((u64 *)f);                    /* ring 3: turno de 10 ms o tecla -> al bucle de user.c */
    if (irq_ticks % SLICE == 0 && f->cs == 0x08 && f->rip >= 0x9000000ull && task_others_ready()) {
        u64 dst = ((f->rsp - 128) & ~15ull) - sizeof(struct frame);
        return dst;                             /* el stub copia el marco ahi y llama a irq_switch() */
    }
    return 0;
}

void irq_init(void)
{
    int i;
    u64 base;
    struct dtr d;
    /* GDT nueva: 0x08 codigo y 0x10 datos del kernel, 0x18/0x20 datos y codigo de usuario (user.c) y el TSS en 0x28 */
    gdt[0] = 0;
    gdt[1] = 0x00AF9A000000FFFFull;
    gdt[2] = 0x00CF92000000FFFFull;
    gdt[3] = 0x00CFF2000000FFFFull;             /* 0x18 datos de usuario (ring 3): selector 0x1B */
    gdt[4] = 0x00AFFA000000FFFFull;             /* 0x20 codigo de usuario de 64 bits: selector 0x23 */
    tss.ist[0] = (u64)(unsigned long)(ist1 + sizeof ist1);
    tss.ist[1] = (u64)(unsigned long)(ist2 + sizeof ist2);
    tss.ist[2] = (u64)(unsigned long)(ist3 + sizeof ist3);
    irq_rsp0 = tss.rsp0;
    tss.iomap = sizeof tss;
    base = (u64)(unsigned long)&tss;
    gdt[5] = (sizeof tss - 1) | ((base & 0xFFFFFF) << 16) | (0x89ull << 40) | (((base >> 24) & 0xFF) << 56);
    gdt[6] = base >> 32;
    d.lim = sizeof gdt - 1;
    d.base = (u64)(unsigned long)gdt;
    __asm__ volatile("lgdt %0" : : "m"(d));
    __asm__ volatile("mov $0x28, %%ax; ltr %%ax" : : : "rax");
    for (i = 0; i < 256; i++) set_gate(i, irq_spurious_tramp, 3);
    set_gate(0, exc0, 2); set_gate(1, exc1, 2); set_gate(2, nmi_entry, 2); set_gate(3, exc3, 2); set_gate(4, exc4, 2);
    set_gate(5, exc5, 2); set_gate(6, exc6, 2); set_gate(7, exc7, 2); set_gate(8, exc8, 2); set_gate(9, exc9, 2);
    set_gate(10, exc10, 2); set_gate(11, exc11, 2); set_gate(12, exc12, 2); set_gate(13, exc13, 2);
    set_gate(14, exc14, 2); set_gate(16, exc16, 2); set_gate(17, exc17, 2); set_gate(18, exc18, 2);
    set_gate(19, exc19, 2); set_gate(20, exc20, 2); set_gate(21, exc21, 2);
    /* El reloj NO puede usar pila IST. Las pilas IST son fijas: si llega un tic mientras el
     * manejador sigue encima de ella (task_yield() hace sti tras cambiar de tarea), el procesador
     * recarga RSP a la cima de ist1 y machaca el marco en uso -> #GP al volver. En QEMU por software
     * casi nunca se daba; con KVM, o en una maquina de verdad, revienta al primer tic desde ring 3.
     * Con ist 0 el procesador usa tss.rsp0 cuando viene de ring 3 (lo pone irq_set_rsp0 por proceso)
     * y la pila actual cuando viene de ring 0: las dos anidan bien. */
    set_gate(0x20, irq0_tramp, 3);              /* IST 3 = trampolin: ver TRAMP arriba (la zona roja) */
    for (i = 0x21; i < 0x28; i++) set_gate(i, irq_other_m_tramp, 3);
    for (i = 0x28; i < 0x30; i++) set_gate(i, irq_other_s_tramp, 3);
    set_gate(0x27, irq_spurious_tramp, 3);
    __asm__ volatile("cli");
    bios_mask1 = inb(0x21);
    bios_mask2 = inb(0xA1);
    irq_kernel_mode();
    irq_on = 1;
    __asm__ volatile("sti");
}

int irq_active(void) { return irq_on; }

/* la llama el stub del reloj ya sobre la pila de la tarea interrumpida: guarda SSE/x87 (el programa pudo estar a
 * media cuenta con xmm) y le pasa la CPU a otra tarea; al volver aqui la tarea sigue donde la interrumpieron.
 * En SMP el manejador ya tomo el candado: se suelta al volver, que es otra vez codigo del programa (la tarea
 * puede volver en otro nucleo: la cuenta del candado viaja con ella, ver task.c). */
void irq_switch(void)
{
    u8 fx[512 + 16];
    u8 *p = (u8 *)(((unsigned long)fx + 15) & ~15ul);
    __asm__ volatile("fxsave64 (%0)" : : "r"(p) : "memory");
    task_preempt();
    __asm__ volatile("fxrstor64 (%0)" : : "r"(p) : "memory");
    if (smp_mode_now() == SMP_TODO)
        bkl_leave();
}

/* temporizador de un AP en modo SMP: le quita la CPU al programa si hay otra tarea esperando */
u64 ap_timer_handler(struct frame *f)
{
    static unsigned n[16];
    int me = cpu_self();
    lapic_eoi();
    perf_tick(f->rip, f->cs, me);
    if (++n[me & 15] % SLICE || f->cs != 0x08 || f->rip < 0x9000000ull)
        return 0;
    if (!bkl_try())
        return 0;
    if (!task_others_ready()) {
        bkl_leave();
        return 0;
    }
    return ((f->rsp - 128) & ~15ull) - sizeof(struct frame);
}

/* ---- SMP: GDT y TSS de cada nucleo (smp.c), y las puertas nuevas ---- */
/* area = 256 bytes del banco de los nucleos (smp.c): ahi van su GDT (7 entradas) y su TSS (el bss del kernel no da) */
void irq_ap_setup(int idx, u64 ist2_top, u64 ist3_top, u64 area)
{
    struct dtr d;
    u64 base, *apgdt = (u64 *)(unsigned long)area;
    struct tss *t = (struct tss *)(unsigned long)(area + 64);
    int i;
    (void)idx;
    for (i = 0; i < 5; i++) apgdt[i] = gdt[i];
    for (i = 0; i < (int)sizeof *t; i++) ((u8 *)t)[i] = 0;
    t->ist[1] = ist2_top;
    t->ist[2] = ist3_top;
    t->iomap = sizeof(struct tss);
    base = (u64)(unsigned long)t;
    apgdt[5] = (sizeof(struct tss) - 1) | ((base & 0xFFFFFF) << 16) | (0x89ull << 40) | (((base >> 24) & 0xFF) << 56);
    apgdt[6] = base >> 32;
    d.lim = 7 * 8 - 1;
    d.base = (u64)(unsigned long)apgdt;
    __asm__ volatile("lgdt %0" : : "m"(d));
    /* el trampolin (smpt.asm) dejo CS = 0x18, que en esta GDT es el segmento de datos de usuario: el primer iretq
     * de una interrupcion daria PROTECCION GENERAL. CS = 0x08 y datos = 0x10, como el nucleo 0 */
    __asm__ volatile("pushq $0x08\n lea 1f(%%rip), %%rax\n pushq %%rax\n lretq\n1:\n"
                     "mov $0x10, %%eax\n mov %%eax, %%ds\n mov %%eax, %%es\n mov %%eax, %%ss\n" : : : "rax", "memory");
    __asm__ volatile("mov $0x28, %%ax; ltr %%ax" : : : "rax");
    d.lim = sizeof idt - 1;
    d.base = (u64)(unsigned long)idt;
    __asm__ volatile("lidt %0" : : "m"(d));
}
void irq_smp_gates(void)
{
    set_gate(0x30, irq_ap_timer_tramp, 3);
    set_gate(0x31, irq_wake_tramp, 3);
    set_gate(0xFF, irq_spurious_tramp, 3);
}

/* espera hasta la siguiente interrupcion (la CPU duerme); sin reloj no hace nada */
void cpu_idle(void)
{
    if (irq_on) {
        int d = bkl_drop();                     /* SMP: no dormir con el candado del kernel */
        __asm__ volatile("sti; hlt" : : : "memory");
        bkl_restore(d);
    } else __asm__ volatile("pause");
}

#else   /* 32 bits: todo sigue por sondeo */
void irq_init(void) {}
int irq_active(void) { return 0; }
void cpu_idle(void) { __asm__ volatile("pause"); }
u64 irq_bios_enter(void) { return 0; }
void irq_bios_leave(u64 st) { (void)st; }
void irq_shutdown(void) {}
#endif
