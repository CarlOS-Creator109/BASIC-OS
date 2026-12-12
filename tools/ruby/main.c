/* main.c - MRUBY.BIN e IRB.BIN: Ruby (mruby 3.3) dentro de BASIC-OS
 *
 * Los dos son el mismo programa compilado dos veces (IRB_MODE o no) sobre la capa Linux de MPLAY
 * (tools/mplay/linux.c): musl + libmruby + el modulo BOS (mruby-bos/), que es la kapi vista desde Ruby.
 *
 *   MRUBY.BIN   corre un programa .rb:  RUNBIN "HD0.1:/APPS/MRUBY.BIN","HD0.1:/HOME/HOLA.RB uno dos"
 *               (lo que va detras del archivo llega a ARGV). Sin argumentos pregunta el archivo.
 *   IRB.BIN     Ruby interactivo: cada linea se evalua al pulsar Enter y se ve el resultado (=> ...).
 *               Las variables se quedan de una linea a otra; un if/def/do sin cerrar pide mas lineas (*).
 *               Flechas arriba/abajo = historial. exit, quit o ESC = salir.
 *
 * Ninguno abre ventana: escriben en la consola de texto (la de BASIC o la ventana TERMINAL del escritorio).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/proc.h>
#include <mruby/compile.h>
#include <mruby/string.h>
#include <mruby/variable.h>
#include <mruby/class.h>
#include "kapi.h"
#include "mod_head.h"
#include "sys/binmeta.h"
#include "tools/mplay/linux.h"

#ifdef IRB_MODE
BIN_META("Description: [ruby] IRB: Ruby interactivo (mruby 3.3) con el modulo BOS\n"
         "Version: 3.3.0\n");
#define NOMBRE "IRB"
#else
BIN_META("Description: [ruby] mruby 3.3: corre programas .rb, con el modulo BOS (la kapi en Ruby)\n"
         "Version: 3.3.0\n");
#define NOMBRE "MRUBY"
#endif

#define WANT_BANKS 4            /* 128 MB de monticulo si los hay */
#define MIN_BANKS  1            /* con 32 MB ya corre */

static void kp(const char *s) { K->print(s); bos_after_kernel(); }
static int  kpoll(void)       { int k = K->poll(); bos_after_kernel(); return k; }
static void ksleep(int ms)    { K->sleep(ms); bos_after_kernel(); }

/* ---- leer una linea del teclado de BOS, con eco, borrar e historial ---- */
#define LMAX 512
#define HN   32
static char hist[HN][LMAX];
static int nh;

/* CP437 -> UTF-8 para las letras del espanol que manda el teclado (a partir de 160; 128-159 son teclas especiales) */
static const char *cp437_utf8(int k)
{
    switch (k) {
    case 0xA0: return "\xC3\xA1"; case 0xA1: return "\xC3\xAD"; case 0xA2: return "\xC3\xB3";
    case 0xA3: return "\xC3\xBA"; case 0xA4: return "\xC3\xB1"; case 0xA5: return "\xC3\x91";
    case 0xA8: return "\xC2\xBF"; case 0xAD: return "\xC2\xA1"; case 0xA6: return "\xC2\xAA";
    case 0xA7: return "\xC2\xBA";
    }
    return 0;
}

static int u8_back(const char *b, int n)        /* cuantos bytes ocupa el ultimo caracter */
{
    int i = n - 1;
    while (i > 0 && ((unsigned char)b[i] & 0xC0) == 0x80) i--;
    return n - i;
}

static void borrar_linea(const char *b, int n)
{
    while (n > 0) { kp("\b"); n -= u8_back(b, n); }
}

/* -1 = ESC */
static int leer(const char *prompt, char *b, int max)
{
    int n = 0, h = nh, k;
    kp(prompt);
    for (;;) {
        k = kpoll();
        if (!k) { ksleep(10); continue; }
        if (k == 13 || k == 10) {
            kp("\n");
            b[n] = 0;
            if (n && (!nh || strcmp(hist[(nh - 1) % HN], b))) {
                memcpy(hist[nh % HN], b, (size_t)n + 1);
                nh++;
            }
            return n;
        }
        if (k == 27) { kp("\n"); b[0] = 0; return -1; }
        if (k == 8 || k == 127) {
            if (n) { n -= u8_back(b, n); kp("\b"); }
            continue;
        }
        if (k == KEY_UP || k == KEY_DOWN) {
            int lo = nh > HN ? nh - HN : 0;
            if (k == KEY_UP && h > lo) h--;
            else if (k == KEY_DOWN && h < nh) h++;
            else continue;
            borrar_linea(b, n);
            if (h == nh) n = 0;
            else { n = (int)strlen(hist[h % HN]); if (n > max - 1) n = max - 1; memcpy(b, hist[h % HN], (size_t)n); }
            b[n] = 0;
            kp(b);
            continue;
        }
        if (k == '\t') k = ' ';
        /* BOS es como la C64: sin Shift las letras salen en MAYUSCULAS. En Ruby eso es al reves de lo normal
         * (casi todo va en minusculas), asi que aqui se invierten: sin Shift minusculas, con Shift mayusculas. */
        if (k >= 'A' && k <= 'Z') k += 32;
        else if (k >= 'a' && k <= 'z') k -= 32;
        if (k >= 32 && k < 127 && n < max - 1) {
            char c[2] = { (char)k, 0 };
            b[n++] = (char)k;
            kp(c);
        } else if (k >= 160 && k < 256) {
            const char *u = cp437_utf8(k);
            int l = u ? (int)strlen(u) : 0;
            if (l && n + l < max) { memcpy(b + n, u, (size_t)l); n += l; b[n] = 0; kp(u); }
        }
    }
}

/* exit/quit de Ruby lanzan BOSExit (mruby-bos/mrblib/bos.rb): no es un error */
/* ESC corta lo que este corriendo (un loop {} sin fin, por ejemplo): mruby llama a esto antes de cada instruccion
 * (MRB_USE_DEBUG_HOOK) y cada 32768 se mira el teclado. Se lanza Interrupt, que es Exception y no StandardError:
 * un "rescue => e" del programa no se lo traga. IRB lo muestra y sigue; MRUBY termina. */
static void esc_hook(mrb_state *mrb, const struct mrb_irep *irep, const mrb_code *pc, mrb_value *regs)
{
    static unsigned n;
    int e;
    (void)irep; (void)pc; (void)regs;
    if (++n & 0x7FFF) return;
    e = K->esc();
    bos_after_kernel();
    if (!e) return;
    while (K->poll()) bos_after_kernel();       /* que la tecla ESC no le llegue despues a IRB (que sale con ESC) */
    bos_after_kernel();
    mrb_raise(mrb, mrb_class_get(mrb, "Interrupt"), "ESC: programa cortado");
}
static void con_esc(mrb_state *mrb)
{
    if (!mrb_class_defined(mrb, "Interrupt"))
        mrb_define_class(mrb, "Interrupt", mrb->eException_class);
    mrb->code_fetch_hook = esc_hook;
    K->esc();                                   /* un ESC viejo no cuenta */
    bos_after_kernel();
}

static int es_salida(mrb_state *mrb, int *status)
{
    struct RClass *c;
    mrb_value st;
    if (!mrb->exc) return 0;
    c = mrb_class_get(mrb, "BOSExit");
    if (!mrb_obj_is_kind_of(mrb, mrb_obj_value(mrb->exc), c)) return 0;
    st = mrb_iv_get(mrb, mrb_obj_value(mrb->exc), mrb_intern_lit(mrb, "@status"));
    if (status) *status = mrb_integer_p(st) ? (int)mrb_integer(st) : 0;
    return 1;
}

static void p_valor(mrb_state *mrb, mrb_value v)
{
    mrb_value s = mrb_funcall(mrb, v, "inspect", 0);
    if (mrb->exc) { mrb->exc = 0; s = mrb_obj_as_string(mrb, v); }
    if (!mrb_string_p(s)) s = mrb_obj_as_string(mrb, v);
    kp(" => ");
    {   /* K->print quiere texto con su cero: se copia por tramos */
        char t[257];
        const char *p = RSTRING_PTR(s);
        mrb_int n = RSTRING_LEN(s), i = 0;
        while (i < n) {
            mrb_int c = n - i > 256 ? 256 : n - i, j, k = 0;
            for (j = 0; j < c; j++) if (p[i + j]) t[k++] = p[i + j];
            t[k] = 0;
            kp(t);
            i += c;
        }
    }
    kp("\n");
}

static void banner(void)
{
    char b[160];
    snprintf(b, sizeof b, "\n%s - mruby %s sobre BASIC-OS. Modulo BOS: BOS.info, BOS.dir \"HD0.1:/\", BOS.basic \"CLS\"\n",
             NOMBRE, MRUBY_RUBY_VERSION);
    kp(b);
}

#ifdef IRB_MODE
/* ---- IRB (sacado de mirb de mruby, con nuestro teclado) ---- */
static mrb_bool bloque_abierto(struct mrb_parser_state *p)
{
    if (p->parsing_heredoc != NULL || p->lex_strterm) return TRUE;
    if (p->nerr > 0) {
        const char fin[] = "syntax error, unexpected end of file";
        return strncmp(p->error_buffer[0].message, fin, sizeof fin - 1) == 0;
    }
    switch (p->lstate) {
    case EXPR_DOT: case EXPR_CLASS: case EXPR_FNAME: case EXPR_VALUE: return TRUE;
    default: return FALSE;
    }
}

static int palabra(const char *s, const char *w)    /* la linea es solo esa palabra (con espacios) */
{
    size_t n = strlen(w);
    while (*s == ' ') s++;
    if (strncmp(s, w, n)) return 0;
    s += n;
    while (*s == ' ' || *s == '\n') s++;
    return *s == 0;
}

static int ruby_main(int argc, char **argv, char **envp)
{
    static char codigo[8192], linea[LMAX];
    mrb_state *mrb;
    mrb_ccontext *cx;
    int abierto = 0, ai, n, salir = 0;
    unsigned keep = 0;
    char prompt[32];
    (void)argc; (void)argv; (void)envp;
    setvbuf(stdout, 0, _IONBF, 0);              /* sin bufer: puts y la salida de BASIC salen en orden */
    setvbuf(stderr, 0, _IONBF, 0);

    mrb = mrb_open();
    if (!mrb) { kp("IRB: no hay memoria para mruby\n"); return 1; }
    con_esc(mrb);
    banner();
    kp("Escribe Ruby y Enter. Flechas = historial. exit o ESC = salir.\n");
    cx = mrb_ccontext_new(mrb);
    cx->capture_errors = TRUE;
    cx->lineno = 1;
    mrb_ccontext_filename(mrb, cx, "(irb)");
    {   /* la variable _ (el ultimo resultado) */
        struct mrb_parser_state *ps = mrb_parse_string(mrb, "_=nil", cx);
        struct RProc *pr = mrb_generate_code(mrb, ps);
        mrb_vm_run(mrb, pr, mrb_top_self(mrb), 0);
        keep = pr->body.irep->nlocals;
        mrb_parser_free(ps);
    }
    ai = mrb_gc_arena_save(mrb);
    codigo[0] = 0;
    while (!salir) {
        struct mrb_parser_state *ps;
        snprintf(prompt, sizeof prompt, "irb(bos):%03d%c ", cx->lineno, abierto ? '*' : '>');
        n = leer(prompt, linea, LMAX - 2);
        if (n < 0) break;
        if (!abierto && (palabra(linea, "exit") || palabra(linea, "quit"))) break;
        if (strlen(codigo) + (size_t)n + 2 >= sizeof codigo) {
            kp("IRB: demasiado codigo de un tiron; se descarta.\n");
            codigo[0] = 0; abierto = 0;
            continue;
        }
        strcat(codigo, linea);
        strcat(codigo, "\n");

        ps = mrb_parser_new(mrb);
        if (!ps) { kp("IRB: sin memoria para el parser\n"); break; }
        ps->s = codigo;
        ps->send = codigo + strlen(codigo);
        ps->lineno = cx->lineno;
        mrb_parser_parse(ps, cx);
        abierto = bloque_abierto(ps);
        if (!abierto) {
            if (ps->nerr > 0) {
                char e[200];
                snprintf(e, sizeof e, "linea %d: %s\n", ps->error_buffer[0].lineno, ps->error_buffer[0].message);
                kp(e);
            } else {
                struct RProc *pr = mrb_generate_code(mrb, ps);
                if (pr) {
                    mrb_value r;
                    if (mrb->c->cibase->u.env) {
                        struct REnv *e = mrb_vm_ci_env(mrb->c->cibase);
                        if (e && MRB_ENV_LEN(e) < pr->body.irep->nlocals)
                            MRB_ENV_SET_LEN(e, pr->body.irep->nlocals);
                    }
                    K->esc(); bos_after_kernel();          /* un ESC de antes no corta esta linea */
                    r = mrb_vm_run(mrb, pr, mrb_top_self(mrb), keep);
                    keep = pr->body.irep->nlocals;
                    if (es_salida(mrb, 0)) {
                        salir = 1;
                    } else if (mrb->exc) {
                        mrb_value ex = mrb_obj_value(mrb->exc);
                        mrb->exc = 0;
                        p_valor(mrb, ex);
                    } else {
                        p_valor(mrb, r);
                        *(mrb->c->ci->stack + 1) = r;      /* _ */
                    }
                }
            }
            codigo[0] = 0;
            mrb_gc_arena_restore(mrb, ai);
        }
        mrb_parser_free(ps);
        cx->lineno++;
    }
    mrb_ccontext_free(mrb, cx);
    mrb_close(mrb);
    kp("Adios desde IRB.\n");
    return 0;
}
#else
/* ---- MRUBY: corre un archivo .rb ---- */
static char *leer_archivo(const char *spec, size_t *len)
{
    char *b = 0, t[4096];
    size_t n = 0;
    int fd = K->f_open(spec, O_RD), r;
    bos_after_kernel();
    if (fd < 0) return 0;
    for (;;) {
        r = K->f_read(fd, t, sizeof t);
        bos_after_kernel();
        if (r <= 0) break;
        b = realloc(b, n + (size_t)r + 1);
        if (!b) break;
        memcpy(b + n, t, (size_t)r);
        n += (size_t)r;
    }
    K->f_close(fd);
    bos_after_kernel();
    if (!b) b = calloc(1, 1);
    if (b) b[n] = 0;
    *len = n;
    return b;
}

static int ruby_main(int argc, char **argv, char **envp)
{
    char linea[LMAX], arch[LMAX], ruta[LMAX + 32];
    const char *a = K->args ? K->args : "";
    char *src = 0;
    size_t len = 0;
    mrb_state *mrb;
    mrb_ccontext *cx;
    mrb_value av;
    int i = 0, k, status = 0;
    (void)argc; (void)argv; (void)envp;
    setvbuf(stdout, 0, _IONBF, 0);              /* sin bufer: puts y la salida de BASIC salen en orden */
    setvbuf(stderr, 0, _IONBF, 0);

    strncpy(linea, a, sizeof linea - 1);
    linea[sizeof linea - 1] = 0;
    while (linea[i] == ' ') i++;
    if (!linea[i]) {
        banner();
        if (leer("Programa .rb (por ejemplo HD0.1:/HOME/BOS/HOLA.RB; ESC = salir): ", linea, LMAX) <= 0)
            return 0;
        i = 0;
        while (linea[i] == ' ') i++;
    }
    for (k = 0; linea[i] && linea[i] != ' ' && k < LMAX - 1; i++) arch[k++] = linea[i];
    arch[k] = 0;

    /* sin disco en la ruta: se prueba tal cual, en la carpeta de casa y en la raiz */
    {   static const char *const pre[] = { "", "HD0.1:/HOME/BOS/", "HD0.1:/", "HD0.1:/APPS/" };
        int j;
        for (j = 0; j < 4 && !src; j++) {
            if (j && strchr(arch, ':')) break;
            snprintf(ruta, sizeof ruta, "%s%s", pre[j], arch);
            src = leer_archivo(ruta, &len);
        }
    }
    if (!src) {
        snprintf(ruta, sizeof ruta, "MRUBY: no encuentro %s\n", arch);
        kp(ruta);
        return 1;
    }

    mrb = mrb_open();
    if (!mrb) { kp("MRUBY: no hay memoria para mruby\n"); free(src); return 1; }
    con_esc(mrb);
    av = mrb_ary_new(mrb);
    while (linea[i]) {                                  /* ARGV: lo que va despues del archivo */
        char w[LMAX];
        while (linea[i] == ' ') i++;
        for (k = 0; linea[i] && linea[i] != ' '; i++) w[k++] = linea[i];
        w[k] = 0;
        if (k) mrb_ary_push(mrb, av, mrb_str_new_cstr(mrb, w));
    }
    mrb_define_global_const(mrb, "ARGV", av);
    mrb_gv_set(mrb, mrb_intern_lit(mrb, "$0"), mrb_str_new_cstr(mrb, ruta));

    cx = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, cx, arch);
    mrb_load_nstring_cxt(mrb, src, len, cx);
    free(src);
    if (es_salida(mrb, &status)) {
        mrb->exc = 0;
    } else if (mrb->exc) {
        mrb_print_error(mrb);
        status = 1;
    }
    mrb_ccontext_free(mrb, cx);
    mrb_close(mrb);
    return status;
}
#endif

/* ---- entrada del modulo (fuera de musl) ---- */
int mod_main(const struct kapi *k)
{
    uint64_t lo, hi, base = 0, bank;
    unsigned n;
    int r;
    K = k;
    if (K->ver < 11 || !K->ram || !K->f_open) {
        K->print("\n" NOMBRE ": este BASIC-OS es muy viejo (hace falta kapi 11 o mas).\n");
        return 1;
    }
    bank = K->ram(RAM_INFO, 0, 2, 0);
    n = (unsigned)K->ram(RAM_INFO, 0, 1, 0);
    if (n > WANT_BANKS) n = WANT_BANKS;
    for (; n >= MIN_BANKS; n--)
        if ((base = K->ram(RAM_ALLOC, 0, n, NOMBRE)))
            break;
    if (!base) {
        K->print("\n" NOMBRE ": no hay bancos de RAM libres (hacen falta 32 MB; mira RAM en BASIC).\n");
        return 1;
    }
    lo = base;
    hi = base + (uint64_t)n * bank;
    r = bos_linux_run(k, lo, hi, ruby_main);
    K->ram(RAM_FREE, base, 0, 0);
    return r;
}
