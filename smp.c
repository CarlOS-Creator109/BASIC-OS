/* smp.c - los demas nucleos del procesador
 *
 * BASIC-OS nacio con un solo nucleo. Aqui se despiertan los otros (ACPI MADT -> INIT + SIPI) y se ponen a trabajar
 * de una de dos maneras (se elige con NUCLEOS en BASIC y se guarda para el siguiente arranque):
 *
 *   AYUDANTES (modo "clasico" de BOS, el de serie): el nucleo 0 sigue siendo el sistema de siempre y los demas
 *     solo hacen trabajos de calculo que se les mandan con K->cpu(CPU_RUN, fn, arg, n): fn(arg, i) para i de 0 a
 *     n-1, repartido entre todos los nucleos (el 0 tambien trabaja) y vuelve cuando se acabaron todos. Un trabajo
 *     no debe llamar al kernel (K->...): solo calcula sobre su memoria. El escritorio lo usa para los fondos.
 *
 *   SMP (como Linux al principio): cualquier tarea (K->task TASK_NEW, p. ej. NetSurf) puede correr en cualquier
 *     nucleo, en paralelo de verdad, con un "candado grande del kernel": el codigo de los programas corre sin
 *     candado en todos los nucleos a la vez, pero el codigo del kernel lo corre un nucleo a la vez. Toda llamada de
 *     un programa al kernel (la tabla K y la de WTK) pasa por una puerta que toma el candado; el candado se suelta
 *     al ceder la CPU (task_yield), al dormir (hlt) y mientras corre codigo de un programa. La tarea 0 (BASIC, el
 *     escritorio, ring 3, las llamadas a la BIOS) se queda en el nucleo 0. Los trabajos de CPU_RUN tambien
 *     funcionan: los hacen los nucleos que esten libres.
 *
 *   UNO: no se despierta a nadie (como antes).
 *
 * Cada nucleo tiene su GDT, su TSS y sus pilas (irq.c), su LAPIC encendido, y en el registro GS la direccion de su
 * "struct pcpu" (gs:0 = su numero). Las llamadas a la BIOS y el regreso de ring 3 recargan GS, asi que despues se
 * vuelve a poner (smp_fix_gs).
 *
 * Solo 64 bits. En 32 bits todo es un nucleo y K->cpu dice 1.
 */
#include "kernel.h"
#include "kapi.h"

#ifdef __x86_64__

#define MAXCPU    16
#define AP_STACK  0x40000u                  /* 256 KB de pila por nucleo (salen del banco "NUCLEOS") */
#define V_TIMER   0x30                      /* temporizador del LAPIC (modo SMP) */
#define V_WAKE    0x31                      /* "hay trabajo" */
#define V_SPUR    0xFF

struct pcpu {
    u32 idx;                                /* gs:0 */
    u32 apic;
    volatile int up;
    volatile int idle;                      /* esta en hlt esperando */
    u64 stack_top;
    u64 jobs;                               /* trabajos hechos (para NUCLEOS) */
    u64 busy_ms;                            /* ms trabajando en tareas (modo SMP) */
};

static struct pcpu cpus[MAXCPU];
static int ncpu = 1, smp_mode, smp_started;
static volatile u32 *lapic;
static u64 smp_bank;
static unsigned lapic_per_ms;               /* cuentas del temporizador del LAPIC por ms */

extern const u8 smpt_blob[], smpt_end[];
void irq_ap_setup(int idx, u64 ist2_top, u64 ist3_top, u64 area);  /* irq.c */
void irq_smp_gates(void);                                 /* irq.c */
void task_ap_loop(int cpu);                               /* task.c: planificador de un AP (modo SMP) */
void bkl_install(void);                                   /* abajo: puertas de la tabla K */

static void wrmsr(u32 msr, u64 v)
{
    __asm__ volatile("wrmsr" : : "c"(msr), "a"((u32)v), "d"((u32)(v >> 32)));
}

/* el numero de este nucleo */
int cpu_self(void)
{
    u32 v;
    if (!smp_started)
        return 0;
    __asm__ volatile("movl %%gs:0, %0" : "=r"(v));
    return (int)v;
}

void smp_fix_gs(void)                       /* tras la BIOS o ring 3 (solo corren en el nucleo 0) */
{
    if (smp_started)
        wrmsr(0xC0000101, (u64)(unsigned long)&cpus[0]);
}

int smp_cpus(void) { return ncpu; }

/* 256 KB para quien reparta trabajo desde el kernel (fb.c: una fila por franja), despues de las pilas */
u32 *smp_scratch(void)
{
    return smp_bank && ncpu > 1 ? (u32 *)(unsigned long)(smp_bank + MAXCPU * AP_STACK) : 0;
}
int smp_mode_now(void) { return smp_started ? smp_mode : SMP_UNO; }

/* ---- LAPIC ---- */
static u32 lr(int reg) { return lapic[reg / 4]; }
static void lw(int reg, u32 v) { lapic[reg / 4] = v; }
void lapic_eoi(void) { if (lapic) lw(0xB0, 0); }
u64 lapic_eoi_reg;                          /* direccion del EOI para los stubs en asm (irq.c) */

static void lapic_on(void)
{
    lw(0xF0, 0x100 | V_SPUR);               /* encendido por software, espuria en 0xFF */
    lw(0x80, 0);                            /* acepta todas las prioridades */
}

static void icr_wait(void)
{
    int i;
    for (i = 0; i < 1000000 && (lr(0x300) & (1u << 12)); i++)
        __asm__ volatile("pause");
}

static void ipi(u32 apic, u32 lo)
{
    icr_wait();
    lw(0x310, apic << 24);
    lw(0x300, lo);
    icr_wait();
}

/* a todos los demas nucleos (no a si mismo) */
static void ipi_others(int vec)
{
    if (ncpu < 2) return;
    icr_wait();
    lw(0x310, 0);
    lw(0x300, 0x000C4000u | (u32)vec);
}

static void spin_ms(unsigned ms)
{
    unsigned t0 = plat_ms_now();
    while (plat_ms_now() - t0 < ms)
        __asm__ volatile("pause");
}

/* ---- ACPI: la tabla MADT dice que nucleos hay ---- */
static int sum_ok(const u8 *p, unsigned n)
{
    u8 s = 0;
    while (n--) s += *p++;
    return s == 0;
}

static const u8 *rsdp_find(void)
{
    u16 seg;
    u64 ebda;
    __asm__ volatile("movw 0x40E, %0" : "=r"(seg));     /* segmento del EBDA en la BDA (gcc no deja leer la direccion 0x40E) */
    ebda = (u64)seg << 4;
    u64 a;
    if (ebda >= 0x80000 && ebda < 0xA0000)
        for (a = ebda; a < ebda + 1024; a += 16)
            if (!memcmp((const void *)(unsigned long)a, "RSD PTR ", 8) && sum_ok((const u8 *)(unsigned long)a, 20))
                return (const u8 *)(unsigned long)a;
    for (a = 0xE0000; a < 0x100000; a += 16)
        if (!memcmp((const void *)(unsigned long)a, "RSD PTR ", 8) && sum_ok((const u8 *)(unsigned long)a, 20))
            return (const u8 *)(unsigned long)a;
    return 0;
}

static const u8 *acpi_map(u64 a)
{
    u32 len;
    if (!a || !map_mmio(a, 64))
        return 0;
    len = *(const u32 *)(unsigned long)(a + 4);
    if (len < 36 || len > 0x100000 || !map_mmio(a, len))
        return 0;
    return (const u8 *)(unsigned long)a;
}

static int madt_read(u32 *apics, int max, u64 *lapic_addr)
{
    const u8 *rsdp = rsdp_find(), *sdt, *madt = 0;
    int xs, n, i, cnt = 0;
    u32 len;
    if (!rsdp)
        return 0;
    if (rsdp[15] >= 2 && *(const u64 *)(rsdp + 24)) {
        sdt = acpi_map(*(const u64 *)(rsdp + 24));
        xs = 8;
    } else {
        sdt = acpi_map(*(const u32 *)(rsdp + 16));
        xs = 4;
    }
    if (!sdt)
        return 0;
    len = *(const u32 *)(sdt + 4);
    n = (int)(len - 36) / xs;
    for (i = 0; i < n && !madt; i++) {
        u64 e = xs == 8 ? *(const u64 *)(sdt + 36 + i * 8) : *(const u32 *)(sdt + 36 + i * 4);
        const u8 *t = acpi_map(e);
        if (t && !memcmp(t, "APIC", 4))
            madt = t;
    }
    if (!madt)
        return 0;
    *lapic_addr = *(const u32 *)(madt + 36);
    len = *(const u32 *)(madt + 4);
    for (i = 44; i + 2 <= (int)len; ) {
        u8 type = madt[i], l = madt[i + 1];
        if (l < 2) break;
        if (type == 0 && l >= 8) {                         /* procesador con LAPIC */
            u32 flags = *(const u32 *)(madt + i + 4);
            if ((flags & 1) && cnt < max)
                apics[cnt++] = madt[i + 3];
        } else if (type == 5 && l >= 12) {                 /* direccion de 64 bits del LAPIC */
            *lapic_addr = *(const u64 *)(madt + i + 4);
        }
        i += l;
    }
    return cnt;
}

/* ---- trabajos repartidos (CPU_RUN) ----
 * Un trabajo a la vez. "next" y "done" llevan arriba el numero de trabajo (gen): un ayudante que llega tarde de un
 * trabajo anterior ve otro gen y no toca nada. */
static struct {
    void (*fn)(void *, int);
    void *arg;
    int n;
    volatile u64 next, done;                /* (gen << 32) | cuantos */
    volatile u32 gen;
    volatile int active;
} job;
static volatile int job_lock;

static int job_help(int me)
{
    int did = 0;
    while (job.active) {
        u64 v = __atomic_fetch_add(&job.next, 1, __ATOMIC_ACQ_REL);
        u32 g = (u32)(v >> 32), i = (u32)v;
        if (g != job.gen || (int)i >= job.n)
            break;
        job.fn(job.arg, (int)i);
        __atomic_fetch_add(&job.done, 1, __ATOMIC_ACQ_REL);
        cpus[me].jobs++;
        did = 1;
    }
    return did;
}

/* ---- un trabajo en segundo plano (CPU_FONDO, 0007) ----
 * A diferencia de CPU_RUN, quien lo manda NO espera: sigue con lo suyo (el escritorio, en el nucleo 0) y mas tarde
 * pregunta con CPU_LISTO. El C64 emula asi el cuadro siguiente en otro nucleo mientras se pinta el actual.
 * Uno a la vez en todo el sistema. est: 0 libre, 1 pendiente, 2 corriendo, 3 hecho (sin recoger). */
static struct { void (*fn)(void *, int); void *arg; volatile int est; } bg;

static int bg_toma(int me)
{
    int uno = 1;
    if (bg.est != 1 || !__atomic_compare_exchange_n(&bg.est, &uno, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return 0;
    bg.fn(bg.arg, 0);
    cpus[me].jobs++;
    __atomic_store_n(&bg.est, 3, __ATOMIC_RELEASE);
    return 1;
}

static long bg_manda(void (*fn)(void *, int), void *arg)
{
    int libre = 0;
    if (ncpu < 2 || !smp_started) return -1;    /* un nucleo: que lo haga el que llama */
    if (!__atomic_compare_exchange_n(&bg.est, &libre, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return 0;                               /* ya hay uno (de este u otro programa) */
    bg.fn = fn;
    bg.arg = arg;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    ipi_others(V_WAKE);
    return 1;
}

/* CPU_LISTO: 1 = ya acabo (o no habia nada) y queda libre; 0 = todavia no. espera != 0: no volver hasta que acabe,
 * y si nadie lo habia tomado aun, se cancela (para cerrar una ventana sin que otro nucleo escriba en su memoria) */
static long bg_listo(int espera)
{
    int tres = 3, uno = 1;
    for (;;) {
        if (bg.est == 0) return 1;
        if (__atomic_compare_exchange_n(&bg.est, &tres, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 1;
        tres = 3;
        if (!espera) return 0;
        if (__atomic_compare_exchange_n(&bg.est, &uno, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 1;
        uno = 1;
        __asm__ volatile("pause");
    }
}

void smp_job_poll(int me)                   /* desde el bucle de espera de un AP */
{
    if (job.active)
        job_help(me);
    if (bg.est == 1)
        bg_toma(me);
}

static void cpu_run(void (*fn)(void *, int), void *arg, int n)
{
    int i;
    u64 target;
    if (n <= 0)
        return;
    if (ncpu < 2 || !smp_started || n == 1 || __atomic_exchange_n(&job_lock, 1, __ATOMIC_ACQUIRE)) {
        for (i = 0; i < n; i++)             /* un nucleo, o ya hay otro trabajo repartido: aqui mismo */
            fn(arg, i);
        return;
    }
    job.fn = fn;
    job.arg = arg;
    job.n = n;
    job.gen++;
    job.done = (u64)job.gen << 32;
    target = job.done + (u64)n;
    __atomic_store_n(&job.next, (u64)job.gen << 32, __ATOMIC_RELEASE);
    job.active = 1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    ipi_others(V_WAKE);
    job_help(cpu_self());
    while (__atomic_load_n(&job.done, __ATOMIC_ACQUIRE) != target)
        __asm__ volatile("pause");
    job.active = 0;
    __atomic_store_n(&job_lock, 0, __ATOMIC_RELEASE);
}

/* bucle de un ayudante: duerme hasta que le avisan */
static void helper_loop(int me)
{
    for (;;) {
        __asm__ volatile("cli");
        if (job.active) {
            job_help(me);
            continue;
        }
        if (bg.est == 1) {                  /* como los de CPU_RUN: con las interrupciones apagadas */
            bg_toma(me);
            continue;
        }
        cpus[me].idle = 1;
        __asm__ volatile("sti; hlt; cli");  /* el IPI que llegue entre la revision y el hlt queda pendiente: no se pierde */
        cpus[me].idle = 0;
    }
}

/* aqui llega cada AP desde smpt.asm, ya en modo largo, con su pila */
void ap_main(u64 idx)
{
    struct pcpu *c = &cpus[idx];
    u64 base = c->stack_top - AP_STACK;
    wrmsr(0xC0000101, (u64)(unsigned long)c);
    /* al fondo de su pila: GDT+TSS (256 B), IST del trampolin (hasta 4 KB) e IST de excepciones (hasta 36 KB) */
    irq_ap_setup((int)idx, base + 0x9000, base + 0x1000, base);
    lapic_on();
    lw(0x350, 0x10000);                     /* LINT0 y LINT1 enmascarados: las IRQ del PIC son del nucleo 0 */
    lw(0x360, 0x10000);
    lw(0x370, 0x10000);                     /* errores del LAPIC: nada */
    c->up = 1;
    if (smp_mode == SMP_TODO) {
        /* temporizador del LAPIC a 1000 Hz: para quitarle la CPU a un programa en este nucleo */
        lw(0x3E0, 0x3);                     /* dividir entre 16 */
        lw(0x320, 0x20000u | V_TIMER);      /* periodico */
        lw(0x380, lapic_per_ms ? lapic_per_ms : 100000);
        task_ap_loop((int)idx);
    }
    helper_loop((int)idx);
}

/* temporizador del LAPIC: cuantas cuentas por ms (contra el PIT del nucleo 0) */
static void lapic_calibrate(void)
{
    unsigned t0;
    u32 c0, c1;
    lw(0x3E0, 0x3);
    lw(0x320, 0x10000 | V_TIMER);           /* enmascarado: solo medir */
    lw(0x380, 0xFFFFFFFFu);
    t0 = plat_ms_now();
    while (plat_ms_now() == t0) ;
    c0 = lr(0x390);
    t0 = plat_ms_now();
    while (plat_ms_now() - t0 < 20) ;
    c1 = lr(0x390);
    lapic_per_ms = (c0 - c1) / 20;
    lw(0x380, 0);
}

/* Lo primero al arrancar (kmain), con cualquier modo, hasta UNO: congelar los demas nucleos.
 * La BIOS (SeaBIOS en QEMU, y muchas de verdad) despierta los APs para contarlos y los deja en un bucle "hlt"
 * en memoria baja; SeaBIOS lo pone justo en 0x10000, donde el arranque carga el kernel. Si un AP despierta (una
 * SMI, por ejemplo; con KVM pasa) ya no encuentra su bucle: corre pedazos del kernel y escribe en cualquier lado.
 * Un INIT los deja en "esperar SIPI", donde no ejecutan nada hasta que smp_init los arranque bien. */
void smp_park(void)
{
    u32 lo, hi;
    volatile u32 *la;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0x1B));
    if (!(lo & (1u << 11)))
        return;                             /* LAPIC apagado: los demas nucleos tampoco corren */
    if (lo & (1u << 10)) {                  /* x2APIC: el ICR es un MSR */
        wrmsr(0x830, 0x000C4500ull);        /* INIT a todos menos a mi */
        return;
    }
    la = (volatile u32 *)map_mmio(((u64)hi << 32 | lo) & ~0xFFFull, 0x1000);
    if (!la)
        return;
    la[0x310 / 4] = 0;
    la[0x300 / 4] = 0x000C4500u;            /* INIT, a todos menos a mi */
}

/* Purple Display: un NMI a los demas nucleos; el que lo recibe se queda parado (nmi_entry, irq.c). No sirve un INIT: si el que
 * fallo no es el nucleo 0, el INIT reiniciaria al 0 y con el la maquina. */
void smp_panico(void)
{
    if (!smp_started || !lapic) return;
    lw(0x300, 0x000C4400u);
}

/* al arrancar (kmain), con el modo guardado */
static u8 font_hi[0x800];                /* 0x7000-0x77FF: la mitad alta de la fuente, mientras esta el trampolin */

void smp_init(int mode)
{
    u32 apics[MAXCPU];
    u64 la = 0xFEE00000ull;
    int n, i, me;
    u32 my;
    smp_mode = mode ? mode : SMP_AYUDANTES;
    if (smp_mode == SMP_UNO || !irq_active())
        return;
    {   /* IA32_APIC_BASE: el LAPIC tiene que estar encendido y en modo xAPIC (registros en memoria). Si el
         * firmware lo dejo en x2APIC (bit 10) o apagado, mejor un solo nucleo que un sistema que se cae */
        u32 lo, hi;
        __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0x1B));
        if (!(lo & (1u << 11)) || (lo & (1u << 10)))
            return;
    }
    n = madt_read(apics, MAXCPU, &la);
    if (n < 2)
        return;
    lapic = (volatile u32 *)map_mmio(la, 0x1000);
    if (!lapic)
        return;
    lapic_eoi_reg = (u64)(unsigned long)&lapic[0xB0 / 4];
    my = lr(0x20) >> 24;
    smp_bank = ram_api(RAM_ALLOC, 0, 1, "NUCLEOS");
    if (!smp_bank)
        return;
    memset((void *)(unsigned long)smp_bank, 0, MAXCPU * AP_STACK);
    lapic_on();
    lapic_calibrate();
    irq_smp_gates();
    cpus[0].idx = 0;
    cpus[0].apic = my;
    cpus[0].up = 1;
    wrmsr(0xC0000101, (u64)(unsigned long)&cpus[0]);
    smp_started = 1;
    /* 0x7000 esta DENTRO de la fuente del sistema (FONT_ADDR 0x6800-0x77FF: los caracteres 0x80-0xFF, o sea las
     * letras con tilde, la n con tilde, los signos de abrir...). Se guarda lo que habia y se devuelve en cuanto los
     * nucleos ya arrancaron: antes, con 2 nucleos o mas, todo lo que dibuja con FONT_ADDR (COSMOS, la consola,
     * las ventanas) sacaba esas letras en blanco o con basura. */
    memcpy(font_hi, (void *)0x7000, sizeof font_hi);
    memcpy((void *)0x7000, smpt_blob, (unsigned long)(smpt_end - smpt_blob));
    me = 1;
    for (i = 0; i < n && me < MAXCPU; i++) {
        struct pcpu *c;
        unsigned t0;
        if (apics[i] == my)
            continue;
        c = &cpus[me];
        c->idx = (u32)me;
        c->apic = apics[i];
        c->stack_top = smp_bank + (u64)(me + 1) * AP_STACK - 64;
        *(volatile u64 *)0x7F00 = c->stack_top;
        *(volatile u64 *)0x7F08 = (u64)(unsigned long)ap_main;
        *(volatile u64 *)0x7F10 = (u64)me;
        *(volatile u64 *)0x7F18 = 0x70000;
        *(volatile u8 *)0x7F20 = 0;
        __asm__ volatile("mfence" : : : "memory");
        ipi(apics[i], 0x00004500);          /* INIT */
        spin_ms(10);
        ipi(apics[i], 0x00004600 | 0x07);   /* SIPI: arranca en 0x7000 */
        spin_ms(2);
        if (!*(volatile u8 *)0x7F20)
            ipi(apics[i], 0x00004600 | 0x07);
        t0 = plat_ms_now();
        while (!c->up && plat_ms_now() - t0 < 300)
            __asm__ volatile("pause");
        if (c->up)
            me++;
        else
            ipi(apics[i], 0x00004500);      /* no contesto: INIT, que no despierte tarde y ejecute la fuente */
    }
    memcpy((void *)0x7000, font_hi, sizeof font_hi);
    ncpu = me;
    if (ncpu > 1 && smp_mode == SMP_TODO)
        bkl_install();
}

/* K->cpu() (kapi v21) */
long cpu_api(int op, void (*fn)(void *, int), void *arg, int n)
{
    switch (op) {
    case CPU_COUNT: return ncpu;
    case CPU_MODE:  return smp_mode_now();
    case CPU_SELF:  return cpu_self();
    case CPU_RUN:   cpu_run(fn, arg, n); return 0;
    case CPU_FONDO: return bg_manda(fn, arg);
    case CPU_LISTO: return bg_listo(n);
    }
    return -1;
}

/* linea i del comando NUCLEOS */
int smp_line(int i, char *o)
{
    static const char *const mn[] = { "", "UNO", "AYUDANTES", "SMP" };
    char t[24];
    int k = 0, v;
    if (i >= ncpu)
        return 0;
    for (v = 0; "NUCLEO "[v]; v++) o[k++] = "NUCLEO "[v];
    o[k++] = (char)('0' + i / 10 % 10); if (o[k - 1] == '0') k--;
    o[k++] = (char)('0' + i % 10);
    for (v = 0; "  APIC "[v]; v++) o[k++] = "  APIC "[v];
    v = (int)cpus[i].apic;
    { int n = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n) o[k++] = t[--n]; }
    if (i == 0) {
        const char *s = "  SISTEMA (MODO ";
        while (*s) o[k++] = *s++;
        s = mn[smp_mode_now()];
        while (*s) o[k++] = *s++;
        o[k++] = ')';
    } else {
        const char *s = smp_mode == SMP_TODO ? "  TAREAS" : (cpus[i].idle ? "  AYUDANTE, LIBRE" : "  AYUDANTE, TRABAJANDO");
        u64 j = cpus[i].jobs;
        int n = 0;
        while (*s) o[k++] = *s++;
        s = "  TRABAJOS ";
        while (*s) o[k++] = *s++;
        do t[n++] = (char)('0' + j % 10); while (j /= 10);
        while (n) o[k++] = t[--n];
    }
    o[k] = 0;
    return 1;
}

#else   /* 32 bits: un nucleo */

int cpu_self(void) { return 0; }
void smp_park(void) {}
void smp_fix_gs(void) {}
int smp_cpus(void) { return 1; }
int smp_mode_now(void) { return SMP_UNO; }
void smp_init(int mode) { (void)mode; }
long cpu_api(int op, void (*fn)(void *, int), void *arg, int n)
{
    int i;
    if (op == CPU_COUNT) return 1;
    if (op == CPU_MODE) return SMP_UNO;
    if (op == CPU_SELF) return 0;
    if (op == CPU_RUN) { for (i = 0; i < n; i++) fn(arg, i); return 0; }
    if (op == CPU_FONDO) return -1;         /* un nucleo: que lo haga el que llama */
    if (op == CPU_LISTO) return 1;
    return -1;
}
int bkl_try(void) { return 1; }
void bkl_enter(void) {}
void bkl_leave(void) {}
int bkl_drop(void) { return 0; }
void bkl_restore(int d) { (void)d; }
int bkl_get_depth(void) { return 0; }
void bkl_set_depth(int d) { (void)d; }
int smp_line(int i, char *o)
{
    const char *s = "NUCLEO 0  (EL SISTEMA DE 32 BITS USA UNO)";
    if (i) return 0;
    while ((*o++ = *s++)) ;
    return 1;
}

#endif

#ifdef __x86_64__
/* ======================= candado grande del kernel (modo SMP) =======================
 * Un solo candado para todo el codigo del kernel, que se puede volver a tomar en el mismo nucleo (cuenta "depth").
 * La cuenta viaja con la tarea: task.c la guarda al cambiar de tarea y la repone al volver. */
static volatile int bkl_owner = -1;
static int bkl_depth;

static int bkl_on(void) { return smp_started && smp_mode == SMP_TODO && ncpu > 1; }

int bkl_try(void)
{
    int me;
    if (!bkl_on()) return 1;
    me = cpu_self();
    if (bkl_owner == me) { bkl_depth++; return 1; }
    if (__sync_bool_compare_and_swap(&bkl_owner, -1, me)) { bkl_depth = 1; return 1; }
    return 0;
}

void bkl_enter(void)
{
    if (!bkl_on()) return;
    while (!bkl_try()) {
        if (job.active)                     /* mientras espera el candado, ayuda con el trabajo repartido */
            job_help(cpu_self());
        __asm__ volatile("pause");
    }
}

void bkl_leave(void)
{
    if (!bkl_on() || bkl_owner != cpu_self()) return;
    if (--bkl_depth <= 0) {
        bkl_depth = 0;
        __atomic_store_n(&bkl_owner, -1, __ATOMIC_RELEASE);
    }
}

/* suelta del todo (para dormir, ceder o correr codigo de un programa); devuelve la cuenta para reponerla */
int bkl_drop(void)
{
    int d;
    if (!bkl_on() || bkl_owner != cpu_self()) return 0;
    d = bkl_depth;
    bkl_depth = 0;
    __atomic_store_n(&bkl_owner, -1, __ATOMIC_RELEASE);
    return d;
}

void bkl_restore(int d)
{
    if (!bkl_on() || d <= 0) return;
    bkl_enter();
    bkl_depth = d;
}

int bkl_get_depth(void) { return bkl_on() && bkl_owner == cpu_self() ? bkl_depth : 0; }
void bkl_set_depth(int d) { if (bkl_on()) bkl_depth = d; }

/* ---- las puertas: cada entrada de la tabla K (y de WTK) pasa a un trocito que toma el candado, llama a la de
 * verdad y lo suelta. La direccion de regreso del que llamo se guarda en una pila de la tarea (task.c), y la
 * llamada se hace con la pila tal cual: asi las funciones con mas de 6 argumentos (los que van en la pila) siguen
 * funcionando. rax (cuantos registros xmm en una variadica) y los 6 de argumentos se conservan. */
#define NGATE 160
u64 bkl_real[NGATE];
void bkl_gate_in(u64 ret);                  /* task.c */
u64 bkl_gate_out(void);
__asm__(".text\n"
        ".globl bkl_gate_common\nbkl_gate_common:\n"
        " push %rdi\n push %rsi\n push %rdx\n push %rcx\n push %r8\n push %r9\n push %rax\n push %r11\n"
        " mov 64(%rsp), %rdi\n"                 /* direccion de regreso del que llamo */
        " sub $8, %rsp\n call bkl_gate_in\n add $8, %rsp\n"
        " pop %r11\n pop %rax\n pop %r9\n pop %r8\n pop %rcx\n pop %rdx\n pop %rsi\n pop %rdi\n"
        " add $8, %rsp\n"                       /* fuera la de regreso: los argumentos de pila quedan donde estaban */
        " lea bkl_real(%rip), %r10\n mov (%r10,%r11,8), %r11\n"
        " call *%r11\n"
        " push %rax\n push %rdx\n"
        " call bkl_gate_out\n"
        " mov %rax, %r11\n pop %rdx\n pop %rax\n push %r11\n ret\n"
        ".p2align 4\n.globl bkl_gates\nbkl_gates:\n"
        ".set i, 0\n.rept 160\n mov $i, %r11d\n jmp bkl_gate_common\n .p2align 4\n.set i, i+1\n.endr\n");
extern const u8 bkl_gates[];
extern const u8 __text_start[], __text_end[];

static int gate_table(u64 *t, int words, int first)
{
    int i, g = first;
    for (i = 0; i < words && g < NGATE; i++)
        if (t[i] >= (u64)(unsigned long)__text_start && t[i] < (u64)(unsigned long)__text_end) {
            bkl_real[g] = t[i];
            t[i] = (u64)(unsigned long)(bkl_gates + g * 16);
            g++;
        }
    return g;
}

void bkl_install(void)
{
    extern const struct kapi kernel_api;
    int g = gate_table((u64 *)(unsigned long)&kernel_api, (int)(sizeof kernel_api / 8), 0);
    extern const unsigned wtk_core_size;
    if (kernel_api.wtk)
        gate_table((u64 *)(unsigned long)kernel_api.wtk, (int)(wtk_core_size / 8), g);
}
#endif
