/* task.c - tareas (las bases de los procesos de BASIC-OS)
 *
 * Multitarea COOPERATIVA: cada tarea tiene su pila y sus registros; el cambio de tarea ocurre cuando alguien
 * espera: kbd_poll() (que llaman todos los bucles que esperan una tecla, el escritorio, iPXE...) llama a
 * task_yield() y la CPU pasa a la siguiente tarea lista. Una tarea que nunca espera ni llama a K->task(TASK_YIELD)
 * se queda con la CPU... salvo que este corriendo codigo de un programa (>= 0x9000000): ahi el reloj (irq.c) se la
 * quita cada 10 ms (preemptiva). El codigo del kernel nunca se interrumpe para cambiar de tarea.
 *
 * La tarea 0 es la de siempre (el kernel, BASIC, el escritorio). Las demas se crean con
 * K->task(TASK_NEW, funcion, argumento, "NOMBRE"): la funcion recibe el argumento (convencion de C normal) y al
 * volver la tarea termina. Las pilas (1 MB cada una) salen de un banco de RAM ("TAREAS") que se pide al crear la
 * primera. Como el cambio solo pasa en una llamada a funcion, no hace falta guardar SSE/x87.
 *
 * Con varios nucleos en modo SMP (smp.c): cada nucleo tiene su tarea actual; una tarea corre en un solo nucleo a la
 * vez (oncpu); la tarea 0 se queda en el nucleo 0 (pin). Un AP sin nada que correr vuelve a su "espera" (la pila
 * con la que arranco, idle_sp) y duerme. Todo esto se hace con el candado grande tomado; la cuenta del candado
 * (bkl) se guarda con la tarea al cambiarla y se repone cuando vuelve, en el nucleo que sea.
 */
#include "kernel.h"
#include "kapi.h"

#define MAXT       32
#define STACK_SZ   0x100000u                /* 1 MB por tarea: 32 tareas = un banco de 32 MB */
#define T_FREE     0
#define T_READY    1
#define T_SLEEP    2
#define T_DEAD     3                         /* termino: su pila se libera desde otra tarea */

struct task {
    unsigned long sp;                        /* pila guardada mientras no corre */
    int state;
    unsigned wake;                           /* T_SLEEP: hasta este ms */
    void (*fn)(void *);
    void *arg;
    unsigned long stack;                     /* base de su pila (0 = la tarea 0) */
    unsigned runs;                           /* veces que recibio la CPU */
    char name[12];
    int oncpu;                               /* SMP: nucleo donde corre ahora (-1 = ninguno) */
    int pin;                                 /* SMP: solo en este nucleo (-1 = cualquiera) */
    int bkl;                                 /* SMP: cuenta del candado grande al cambiarla */
    int shn;                                 /* SMP: pila de regresos de las puertas de la tabla K (smp.c), que vive */
};                                           /* al fondo de la pila de la tarea (la 0: sh0) */


#define NCPU_T 16
static struct task T[MAXT];
#ifdef __x86_64__
#define SH_MAX 64
static u64 sh0[SH_MAX];
static u64 *sh_of(int i) { return i <= 0 ? sh0 : (u64 *)(unsigned long)T[i].stack; }
#endif
static int curt[NCPU_T], inited;
static unsigned long stack_bank;
static int in_yields[NCPU_T];
static unsigned long idle_sp[NCPU_T];
#define cur      curt[cpu_self()]
#define in_yield in_yields[cpu_self()]
static int smp_on(void) { return smp_mode_now() == SMP_TODO; }

/* cambio de pila: guarda los registros que C espera conservados en la pila actual, deja el puntero en *save,
 * carga new_sp y saca de ahi los de la otra tarea */
void task_swap(unsigned long *save, unsigned long new_sp);
#ifdef __x86_64__
__asm__(".text\n.globl task_swap\ntask_swap:\n"
        "push %rbp\npush %rbx\npush %r12\npush %r13\npush %r14\npush %r15\n"
        "mov %rsp, (%rdi)\nmov %rsi, %rsp\n"
        "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbx\npop %rbp\nret\n");
#else
__asm__(".text\n.globl task_swap\ntask_swap:\n"
        "mov 4(%esp), %eax\nmov 8(%esp), %edx\n"
        "push %ebp\npush %ebx\npush %esi\npush %edi\n"
        "mov %esp, (%eax)\nmov %edx, %esp\n"
        "pop %edi\npop %esi\npop %ebx\npop %ebp\nret\n");
#endif

static void set_name(struct task *t, const char *n)
{
    int k = 0;
    if (n) for (; n[k] && k < 11; k++) t->name[k] = n[k];
    t->name[k] = 0;
}

static void task_init(void)
{
    int i;
    for (i = 0; i < MAXT; i++) { T[i].state = T_FREE; T[i].oncpu = -1; T[i].pin = -1; }
    T[0].state = T_READY;
    T[0].oncpu = 0;
    T[0].pin = 0;                            /* BASIC, el escritorio, ring 3 y la BIOS: siempre en el nucleo 0 */
    set_name(&T[0], "KERNEL");
    for (i = 0; i < NCPU_T; i++) curt[i] = -1;
    curt[0] = 0;
    inited = 1;
}

static void task_entry(void);

/* las tareas que terminaron (su pila se puede reusar en cuanto no estemos parados encima de ella) */
static void reap(void)
{
    int i;
    for (i = 1; i < MAXT; i++)
        if (T[i].state == T_DEAD && i != cur && T[i].oncpu < 0)
            T[i].state = T_FREE;
}

static int can_run(int i, int me)
{
    return (T[i].oncpu < 0 || T[i].oncpu == me) && (T[i].pin < 0 || T[i].pin == me);
}

/* elige la siguiente tarea lista y cambia a ella; 0 si no hay otra */
static int switch_next(void)
{
    int i, n, prev, me = cpu_self(), from = curt[me] < 0 ? 0 : curt[me];
    unsigned now = (unsigned)plat_ms_now();
    for (n = 1; n <= MAXT; n++) {
        i = (from + n) % MAXT;
        if (!can_run(i, me))
            continue;
        if (T[i].state == T_SLEEP && (int)(now - T[i].wake) >= 0)
            T[i].state = T_READY;
        if (T[i].state == T_READY)
            break;
    }
    prev = curt[me];
    if (n > MAXT || i == prev) {
        /* nada mas que correr: si la actual puede seguir, sigue; si no (durmio o termino) un AP vuelve a su espera */
        if (prev < 0 || T[prev].state == T_READY || me == 0)
            return 0;
        T[prev].oncpu = -1;
        T[prev].bkl = bkl_get_depth();
        curt[me] = -1;
        task_swap(&T[prev].sp, idle_sp[me]);
        bkl_set_depth(T[cur].bkl);
        return 1;
    }
    if (prev >= 0) {
        T[prev].oncpu = -1;
        T[prev].bkl = bkl_get_depth();
    }
    T[i].oncpu = me;
    curt[me] = i;
    T[i].runs++;
    task_swap(prev >= 0 ? &T[prev].sp : &idle_sp[me], T[i].sp);
    if (cur >= 0)                            /* volvio esta tarea (o la espera del AP), quiza en otro nucleo */
        bkl_set_depth(T[cur].bkl);
    return 1;
}

/* para el reloj: hay alguna otra tarea que podria correr (no mira el reloj de las dormidas: eso lo hace el cambio) */
int task_others_ready(void)
{
    int i;
    if (!inited || in_yield)
        return 0;
    for (i = 0; i < MAXT; i++)
        if (i != cur && can_run(i, cpu_self()) && (T[i].state == T_READY || T[i].state == T_SLEEP))
            return 1;
    if (cur >= 0 && T[cur].state == T_DEAD)
        return 1;                            /* la mataron mientras corria en este nucleo: hay que dejarla */
    return 0;
}

/* desde la interrupcion del reloj (interrupciones apagadas; las vuelve a prender el iretq) */
void task_preempt(void)
{
    if (!inited || in_yield)
        return;
    in_yield = 1;
    switch_next();
    in_yield = 0;
}

void task_yield(void)
{
    if (!inited || in_yield)
        return;
    in_yield = 1;
    switch_next();
    in_yield = 0;
    if (irq_active())
        __asm__ volatile("sti");               /* si nos dejo aqui una tarea interrumpida por el reloj */
    if (smp_on()) {                            /* SMP: ceder tambien es soltar el candado un momento */
        int d = bkl_drop();
        __asm__ volatile("pause");
        bkl_restore(d);
    }
    reap();
}

static void task_entry(void)
{
    struct task *t = &T[cur];
    in_yield = 0;
    t->shn = 0;
    if (smp_on()) {
        bkl_set_depth(1);                    /* la tomo el planificador que la puso a correr */
        if (irq_active())
            __asm__ volatile("sti");
        if ((unsigned long)t->fn >= 0x9000000ul) {
            bkl_drop();                      /* codigo de un programa: sin candado, en paralelo con los demas nucleos */
            t->fn(t->arg);
            bkl_restore(1);
        } else
            t->fn(t->arg);
        t = &T[cur];
    } else {
        if (irq_active())
            __asm__ volatile("sti");
        t->fn(t->arg);
    }
    t->state = T_DEAD;                       /* ya no vuelve a recibir la CPU */
    for (;;)
        task_yield();
}

#ifdef __x86_64__
/* ---- SMP ---- */
/* el bucle de un AP en modo SMP: corre tareas; si no hay, ayuda con CPU_RUN o duerme */
void smp_job_poll(int me);
void task_ap_loop(int me)
{
    if (!inited) task_init();
    curt[me] = -1;
    in_yields[me] = 0;
    bkl_enter();
    for (;;) {
        in_yields[me] = 1;
        switch_next();
        in_yields[me] = 0;
        reap();
        bkl_drop();
        __asm__ volatile("cli");
        smp_job_poll(me);
        __asm__ volatile("sti; hlt; cli");   /* el reloj del LAPIC (1 ms) o un aviso lo despiertan */
        smp_job_poll(me);                    /* el aviso suele ser un trabajo: antes que el candado */
        bkl_enter();
    }
}

/* puertas de la tabla K (smp.c): el candado y la direccion de regreso, en la pila de la tarea */
void bkl_gate_in(u64 ret)
{
    int i;
    bkl_enter();
    i = cur >= 0 ? cur : 0;
    if (T[i].shn < SH_MAX)
        sh_of(i)[T[i].shn] = ret;
    T[i].shn++;
}
u64 bkl_gate_out(void)
{
    int i = cur >= 0 ? cur : 0;
    u64 r;
    --T[i].shn;
    r = sh_of(i)[T[i].shn < SH_MAX ? T[i].shn : SH_MAX - 1];
    bkl_leave();
    return r;
}
#endif

static int task_new(void (*fn)(void *), void *arg, const char *name)
{
    int i;
    unsigned long *sp;
    if (!inited) task_init();
    if (!fn) return -1;
    if (!stack_bank) {
        stack_bank = (unsigned long)ram_api(RAM_ALLOC, 0, 1, "TAREAS");
        if (!stack_bank) return -1;
    }
    reap();
    for (i = 1; i < MAXT; i++)
        if (T[i].state == T_FREE) break;
    if (i >= MAXT) return -1;
    T[i].stack = stack_bank + (unsigned long)(i - 1) * STACK_SZ;
    T[i].fn = fn;
    T[i].arg = arg;
    T[i].runs = 0;
    T[i].oncpu = -1;
    T[i].pin = -1;
    T[i].shn = 0;
    set_name(&T[i], name ? name : "TAREA");
    /* pila inicial: lo que task_swap va a sacar (registros en cero) y luego "ret" a task_entry */
    sp = (unsigned long *)(T[i].stack + STACK_SZ - 64);
    *--sp = 0;                               /* alineacion: al entrar a task_entry la pila queda como tras un call */
    *--sp = (unsigned long)task_entry;
#ifdef __x86_64__
    { int k; for (k = 0; k < 6; k++) *--sp = 0; }
#else
    { int k; for (k = 0; k < 4; k++) *--sp = 0; }
#endif
    T[i].sp = (unsigned long)sp;
    T[i].state = T_READY;
    return i;
}

/* K->task():
 *   TASK_NEW     fn, arg, nombre -> numero de tarea (o -1)
 *   TASK_YIELD   cede la CPU
 *   TASK_SLEEP   arg = milisegundos (desde una tarea que no sea la 0; en la 0 equivale a esperar)
 *   TASK_EXIT    termina la tarea actual (no vuelve; en la tarea 0 no hace nada)
 *   TASK_KILL    arg = numero: la termina (no puede ser la 0 ni la actual)
 *   TASK_KILLRANGE fn = desde, arg = hasta: termina las tareas cuyo codigo esta en ese rango (programa que se cerro)
 *   TASK_SELF    -> numero de la tarea actual
 *   TASK_COUNT   -> tareas vivas */
/* SMP: espera (soltando el candado) a que la tarea i deje de correr en otro nucleo */
static void task_wait_off(int i)
{
    unsigned t0 = (unsigned)plat_ms_now();
    while (T[i].oncpu >= 0 && T[i].oncpu != cpu_self() && (unsigned)plat_ms_now() - t0 < 2000) {
        int d = bkl_drop();
        __asm__ volatile("pause");
        bkl_restore(d);
    }
}

long task_api(int op, void (*fn)(void *), void *arg, const char *name)
{
    int i, n;
    if (!inited) task_init();
    switch (op) {
    case TASK_NEW:
        return task_new(fn, arg, name);
    case TASK_YIELD:
        task_yield();
        return 0;
    case TASK_SLEEP: {
        unsigned ms = (unsigned)(unsigned long)arg;
        if (cur == 0) {
            unsigned t0 = (unsigned)plat_ms_now();
            while ((unsigned)plat_ms_now() - t0 < ms) task_yield();
            return 0;
        }
        T[cur].wake = (unsigned)plat_ms_now() + ms;
        T[cur].state = T_SLEEP;
        task_yield();
        return 0;
    }
    case TASK_EXIT:
        if (cur == 0) return -1;
        T[cur].state = T_DEAD;
        for (;;) task_yield();
    case TASK_KILL:
        i = (int)(long)arg;
        if (i <= 0 || i >= MAXT || i == cur || T[i].state == T_FREE) return -1;
        T[i].state = T_DEAD;                 /* se libera en reap() cuando ya no este corriendo en ningun nucleo */
        task_wait_off(i);
        return 0;
    case TASK_KILLRANGE:
        for (n = 0, i = 1; i < MAXT; i++)
            if (i != cur && T[i].state != T_FREE && (unsigned long)T[i].fn >= (unsigned long)fn &&
                (unsigned long)T[i].fn < (unsigned long)arg) {
                T[i].state = T_DEAD;
                task_wait_off(i);            /* su codigo se va a borrar: que ningun nucleo siga dentro */
                n++;
            }
        reap();
        return n;
    case TASK_SELF:
        return cur;
    case TASK_COUNT:
        for (n = 0, i = 0; i < MAXT; i++) n += T[i].state == T_READY || T[i].state == T_SLEEP;
        return n;
    }
    return -1;
}

/* linea i del comando TAREAS (0 = no hay mas) */
int task_line(int i, char *out)
{
    static const char *const st[] = { "", "LISTA", "DORMIDA", "TERMINO" };
    int k, line = 0;
    char *o = out;
    if (!inited) task_init();
    for (k = 0; k < MAXT; k++) {
        unsigned v;
        char t[12];
        int n = 0;
        const char *p;
        if (T[k].state == T_FREE) continue;
        if (line++ != i) continue;
        v = (unsigned)k;
        do t[n++] = (char)('0' + v % 10); while (v /= 10);
        while (n) *o++ = t[--n];
        *o++ = ' '; *o++ = ' ';
        for (p = T[k].name; *p; p++) *o++ = *p;
        for (n = (int)(p - T[k].name); n < 12; n++) *o++ = ' ';
        for (p = (k == cur || T[k].oncpu >= 0) ? "CORRIENDO" : st[T[k].state]; *p; p++) *o++ = *p;
        if (T[k].oncpu >= 0 && smp_cpus() > 1) {
            for (p = " EN "; *p; p++) *o++ = *p;
            *o++ = (char)('0' + T[k].oncpu % 10);
        }
        *o++ = ' '; *o++ = ' ';
        v = T[k].runs;
        n = 0;
        do t[n++] = (char)('0' + v % 10); while (v /= 10);
        while (n) *o++ = t[--n];
        for (p = " TURNOS"; *p; p++) *o++ = *p;
        *o = 0;
        return 1;
    }
    return 0;
}
