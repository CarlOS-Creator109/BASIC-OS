/* basic.c - Interprete de BASIC para PC BASIC
 *
 * Enteros de 32 bits, variables A-Z, programas con numero de linea y modo
 * directo. Sin dependencias de libc: todo lo que toca hardware pasa por las
 * funciones plat_*() declaradas en basic.h.
 */
#include "basic.h"
#include "store.h"
#include "fs.h"
#include "kapi.h"

#define MAX_LINES 304
#define LINE_LEN  128
#define GOSUB_MAX 16
#define FOR_MAX   8

struct line   { int num; char text[LINE_LEN]; };
struct gframe { int pc; const char *tp; };
struct fframe { int var; int limit; int step; int pc; const char *tp; };

static struct line   prog[MAX_LINES];
static int           nlines;
static int           vars[26];
#define STR_MAX 127
static char          svars[26][STR_MAX + 1];
static struct gframe gstack[GOSUB_MAX];
static int           gsp;
static struct fframe fstack[FOR_MAX];
static int           fsp;
static char          imm[LINE_LEN];

static const char   *tp;        /* puntero de texto actual */
static int           pc;        /* indice de linea actual (-1 = modo directo) */
static int           running;
static int           jumped;    /* la sentencia cambio pc/tp */
static const char   *err;
static unsigned int  rng = 2463534242u;

/* ------------------------------------------------------------------ */
/* utilidades                                                          */
/* ------------------------------------------------------------------ */

static int  is_digit(char c) { return c >= '0' && c <= '9'; }
static int  is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static char up(char c)       { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

static void puts_(const char *s)
{
    while (*s)
        plat_putc(*s++);
}

static void print_int(int v)
{
    char b[12];
    int i = 0;
    unsigned int u;

    if (v < 0) {
        plat_putc('-');
        u = 0u - (unsigned int)v;
    } else {
        u = (unsigned int)v;
    }
    if (u == 0)
        b[i++] = '0';
    while (u) {
        b[i++] = (char)('0' + u % 10);
        u /= 10;
    }
    while (i)
        plat_putc(b[--i]);
}

/* ---- carpeta actual y prompt estilo Unix ------------------------------------------------
 * El BASIC clasico no tiene carpeta actual: las rutas van completas ("HD0.1:/BIN/COSA"). Aqui
 * se le anade una, solo para el prompt y para CD; los comandos siguen aceptando rutas completas.
 * La raiz de la unidad se escribe "~", y debajo cuelgan las carpetas del sistema:
 *     ~               -> la raiz
 *     ~/BIN           -> /BIN
 *     ~/HOME/BOS      -> /HOME/BOS
 */
static char cwd[96] = "/";
static char prompt_sig = '#';               /* '#' root, '$' usuario normal (lo movera SUDO) */

const char *basic_cwd(void) { return cwd; }

/* Normaliza en sitio: quita "." y resuelve "..", deja siempre una ruta que empieza por '/'
 * y que no termina en '/' (salvo la raiz). */
static void cwd_norm(char *p)
{
    char out[96];
    int i = 0, o = 0;
    out[o++] = '/';
    while (p[i]) {
        int ini, len;
        while (p[i] == '/') i++;
        ini = i;
        while (p[i] && p[i] != '/') i++;
        len = i - ini;
        if (!len) continue;
        if (len == 1 && p[ini] == '.') continue;
        if (len == 2 && p[ini] == '.' && p[ini + 1] == '.') {
            while (o > 1 && out[o - 1] != '/') o--;
            if (o > 1) o--;
            continue;
        }
        if (o > 1 && o < (int)sizeof out - 1) out[o++] = '/';
        { int k; for (k = 0; k < len && o < (int)sizeof out - 1; k++) out[o++] = p[ini + k]; }
    }
    out[o] = 0;
    { int k = 0; while (out[k] && k < (int)sizeof out - 1) { p[k] = out[k]; k++; } p[k] = 0; }
}

/* Imprime la ruta y el prompt, en dos lineas:
 *     ~/BIN
 *     basic@os READY #:
 */
void basic_prompt(void)
{
    puts_("~");
    if (cwd[1])
        puts_(cwd);
    puts_("\nbasic@os READY ");
    plat_putc(prompt_sig);
    puts_(":\n");
}


static void fail(const char *msg)
{
    if (!err)
        err = msg;
}

static void skip_ws(void)
{
    while (*tp == ' ' || *tp == '\t')
        tp++;
}

/* Si el texto actual empieza con la palabra clave w (y no sigue una letra),
 * la consume y devuelve 1. */
static int kw(const char *w);
#ifdef __x86_64__
/* 0007: la comparacion de la primera letra va en linea en cada sitio, y solo se llama a kw() si coincide. La cadena
 * de comandos de exec_statement prueba decenas de palabras por sentencia y casi todas fallan en la primera letra:
 * el costo era la llamada en si. En 32 bits no: no cabe (son ~150 sitios). */
#define kw(w) ((*tp & 0xDF) == (w)[0] && (kw)(w))
#endif
static int (kw)(const char *w)
{
    const char *p = tp;
    if ((*p & 0xDF) != *w)                      /* la primera letra descarta casi todas sin mas (mayus o minus) */
        return 0;
    while (*w) {
        if (up(*p) != *w)
            return 0;
        p++;
        w++;
    }
    if (is_alpha(*p))
        return 0;
    tp = p;
    return 1;
}

static int isqrt(int n)
{
    unsigned int x, r = 0, bit = 1u << 30;
    if (n <= 0)
        return 0;
    x = (unsigned int)n;
    while (bit > x)
        bit >>= 2;
    while (bit) {
        if (x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (int)r;
}

static unsigned int rnd32(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* ------------------------------------------------------------------ */
/* expresiones                                                         */
/* ------------------------------------------------------------------ */

static int expr(void);

static int paren_arg(void)
{
    int v;
    skip_ws();
    if (*tp != '(') {
        fail("SYNTAX  ERROR");
        return 0;
    }
    tp++;
    v = expr();
    skip_ws();
    if (*tp == ')')
        tp++;
    else
        fail("SYNTAX  ERROR");
    return v;
}

static int hexval(char c)
{
    c = up(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}


/* ------------------------------------------------------------------ */
/* cadenas: A$..Z$, "literales", +, CHR$ STR$ LEFT$ RIGHT$ MID$ INKEY$ */
/* ------------------------------------------------------------------ */

static void sexpr(char *out);

static int slen(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void sappend(char *dst, const char *src)
{
    int n = slen(dst);
    while (*src && n < STR_MAX)
        dst[n++] = *src++;
    dst[n] = 0;
}

static void expect(char c)
{
    skip_ws();
    if (*tp == c)
        tp++;
    else
        fail("SYNTAX  ERROR");
}

/* Empieza aqui una expresion de cadena? (no consume nada) */
static int str_start(void)
{
    const char *s;
    int r;

    skip_ws();
    if (*tp == '"')
        return 1;
    if (is_alpha(*tp) && tp[1] == '$')
        return 1;
    s = tp;
    r = kw("CHR$") || kw("STR$") || kw("LEFT$") || kw("RIGHT$") || kw("MID$") || kw("INKEY$");
    tp = s;
    return r;
}

static void num_to_str(char *out, int v)
{
    char b[12];
    int i = 0, n = 0;
    unsigned int u;

    if (v < 0) {
        out[n++] = '-';
        u = 0u - (unsigned int)v;
    } else {
        out[n++] = ' ';                         /* como el C64: espacio en vez de signo */
        u = (unsigned int)v;
    }
    if (u == 0)
        b[i++] = '0';
    while (u) {
        b[i++] = (char)('0' + u % 10);
        u /= 10;
    }
    while (i)
        out[n++] = b[--i];
    out[n] = 0;
}

static void sprim(char *out)
{
    char t[STR_MAX + 1];
    int a, b, n, i;

    out[0] = 0;
    skip_ws();
    if (*tp == '"') {
        n = 0;
        tp++;
        while (*tp && *tp != '"') {
            if (n < STR_MAX)
                out[n++] = *tp;
            tp++;
        }
        out[n] = 0;
        if (*tp == '"')
            tp++;
    } else if (is_alpha(*tp) && tp[1] == '$') {
        sappend(out, svars[up(*tp) - 'A']);
        tp += 2;
    } else if (kw("CHR$")) {
        a = paren_arg();
        if (a > 0 && a < 256) {
            out[0] = (char)a;
            out[1] = 0;
        }
    } else if (kw("STR$")) {
        a = paren_arg();
        num_to_str(out, a);
    } else if (kw("LEFT$")) {
        expect('(');
        sexpr(t);
        expect(',');
        a = expr();
        expect(')');
        n = slen(t);
        if (a < 0)
            a = 0;
        if (a > n)
            a = n;
        for (i = 0; i < a; i++)
            out[i] = t[i];
        out[i] = 0;
    } else if (kw("RIGHT$")) {
        expect('(');
        sexpr(t);
        expect(',');
        a = expr();
        expect(')');
        n = slen(t);
        if (a < 0)
            a = 0;
        if (a > n)
            a = n;
        for (i = 0; i < a; i++)
            out[i] = t[n - a + i];
        out[i] = 0;
    } else if (kw("MID$")) {
        expect('(');
        sexpr(t);
        expect(',');
        a = expr();
        b = STR_MAX;
        skip_ws();
        if (*tp == ',') {
            tp++;
            b = expr();
        }
        expect(')');
        if (a < 1 || b < 0) {
            fail("ILLEGAL QUANTITY  ERROR");
            return;
        }
        n = slen(t);
        for (i = 0; a - 1 + i < n && i < b; i++)
            out[i] = t[a - 1 + i];
        out[i] = 0;
    } else if (kw("INKEY$")) {
        a = plat_inkey();
        if (a) {
            out[0] = (char)a;
            out[1] = 0;
        }
    } else {
        fail("TYPE MISMATCH  ERROR");
    }
}

static void sexpr(char *out)
{
    char t[STR_MAX + 1];

    sprim(out);
    for (;;) {
        skip_ws();
        if (err || *tp != '+')
            break;
        tp++;
        sprim(t);
        sappend(out, t);
    }
}

/* a <op> b con cadenas; el operador esta en el texto. Devuelve -1 / 0 */
static int str_rel(const char *a)
{
    char b[STR_MAX + 1];
    int op, c, i = 0;

    skip_ws();
    if (tp[0] == '<' && tp[1] == '>')      { tp += 2; op = 5; }
    else if (tp[0] == '<' && tp[1] == '=') { tp += 2; op = 3; }
    else if (tp[0] == '>' && tp[1] == '=') { tp += 2; op = 6; }
    else if (tp[0] == '<')                 { tp += 1; op = 1; }
    else if (tp[0] == '>')                 { tp += 1; op = 4; }
    else if (tp[0] == '=')                 { tp += 1; op = 2; }
    else {
        fail("TYPE MISMATCH  ERROR");
        return 0;
    }
    sexpr(b);
    while (a[i] && a[i] == b[i])
        i++;
    c = (unsigned char)a[i] < (unsigned char)b[i] ? 1 : (a[i] == b[i] ? 2 : 4);
    return (op & c) ? -1 : 0;
}

static int __attribute__((noinline)) str_cmp_expr(void)
{
    char a[STR_MAX + 1];
    sexpr(a);
    if (err)
        return 0;
    return str_rel(a);
}

/* LEN ASC VAL: reciben una cadena y devuelven un numero */
static int __attribute__((noinline)) str_numfn(int which)
{
    char t[STR_MAX + 1];
    int v = 0, neg = 0, i = 0;

    expect('(');
    sexpr(t);
    expect(')');
    if (err)
        return 0;
    if (which == 0)
        return slen(t);
    if (which == 1)
        return (unsigned char)t[0];
    while (t[i] == ' ')
        i++;
    if (t[i] == '-') { neg = 1; i++; }
    else if (t[i] == '+') i++;
    while (is_digit(t[i])) {
        v = (int)((unsigned int)v * 10u + (unsigned int)(t[i] - '0'));
        i++;
    }
    return neg ? (int)(0u - (unsigned int)v) : v;
}


static int primary(void)
{
    int v;
    char c;

    skip_ws();
    c = *tp;

    /* una letra sola es una variable: ninguna funcion tiene una letra, asi que no hace falta probarlas todas */
    if (is_alpha(c) && !is_alpha(tp[1]) && tp[1] != '$') {
        tp++;
        return vars[up(c) - 'A'];
    }
    if (is_digit(c)) {
        v = 0;
        while (is_digit(*tp)) {
            v = (int)((unsigned int)v * 10u + (unsigned int)(*tp - '0'));
            tp++;
        }
        return v;
    }
    if (c == '&') {                         /* hexadecimal: &H1F o &1F */
        tp++;
        if (up(*tp) == 'H')
            tp++;
        v = 0;
        while (hexval(*tp) >= 0) {
            v = (int)(((unsigned int)v << 4) | (unsigned int)hexval(*tp));
            tp++;
        }
        return v;
    }
    if (c == '(') {
        tp++;
        v = expr();
        skip_ws();
        if (*tp == ')')
            tp++;
        else
            fail("SYNTAX  ERROR");
        return v;
    }
    if (kw("ABS")) { v = paren_arg(); return v < 0 ? (int)(0u - (unsigned int)v) : v; }
    if (kw("SGN")) { v = paren_arg(); return v > 0 ? 1 : (v < 0 ? -1 : 0); }
    if (kw("SQR")) { v = paren_arg(); return isqrt(v); }
    if (kw("RND")) { v = paren_arg(); return v > 0 ? (int)(rnd32() % (unsigned int)v) : 0; }
    if (kw("TIMER")) return (int)plat_ms();     /* milisegundos desde el arranque */
    if (kw("FRE")) { (void)paren_arg(); return basic_bytes_free(); }
    if (kw("PEEK")) { v = paren_arg(); return plat_peek((unsigned int)v); }
    if (kw("LEN"))  return str_numfn(0);
    if (kw("ASC"))  return str_numfn(1);
    if (kw("VAL"))  return str_numfn(2);
    if (kw("MOUSEX")) return plat_mouse(0);
    if (kw("MOUSEY")) return plat_mouse(1);
    if (kw("MOUSEB")) return plat_mouse(2);
    if (kw("KEYDOWN")) { v = paren_arg(); return plat_keydown(v) ? -1 : 0; }
    if (kw("HIT")) {                        /* HIT(a, b): los sprites a y b se tocan (BMG) */
        int a, b;
        skip_ws();
        if (*tp != '(') { fail("SYNTAX  ERROR"); return 0; }
        tp++;
        a = expr();
        skip_ws();
        if (*tp != ',') { fail("SYNTAX  ERROR"); return 0; }
        tp++;
        b = expr();
        skip_ws();
        if (*tp != ')') { fail("SYNTAX  ERROR"); return 0; }
        tp++;
        v = plat_bmg(7, a, b, 0, 0);
        if (v < 0) { fail("ILLEGAL QUANTITY  ERROR"); return 0; }
        return v ? -1 : 0;
    }
    if (kw("CDTRACK") || kw("CDTIME")) {
        int t = 0, sec = 0;
        int isTrack = tp[-1] == 'K' || tp[-1] == 'k';
        plat_cd_status(&t, &sec);
        return isTrack ? t : sec;
    }
    if (kw("XMAX")) return plat_gfx_w() - 1;
    if (kw("YMAX")) return plat_gfx_h() - 1;

    if (c == '"' || (is_alpha(c) && tp[1] == '$')) {
        fail("TYPE MISMATCH  ERROR");
        return 0;
    }

    if (is_alpha(c)) {
        int i = up(c) - 'A';
        tp++;
        if (is_alpha(*tp)) {
            fail("SYNTAX  ERROR");
            return 0;
        }
        return vars[i];
    }
    fail("SYNTAX  ERROR");
    return 0;
}

static int unary(void)
{
    skip_ws();
    if (*tp == '-') {
        tp++;
        return (int)(0u - (unsigned int)unary());
    }
    if (*tp == '+') {
        tp++;
        return unary();
    }
    return primary();
}

static int mul_expr(void)
{
    int v = unary();
    for (;;) {
        int b;
        skip_ws();
        if (*tp == '*') {
            tp++;
            b = unary();
            v = (int)((unsigned int)v * (unsigned int)b);
        } else if (*tp == '/' || *tp == '%' || kw("MOD")) {
            int is_div = (*tp == '/');
            if (*tp == '/' || *tp == '%')
                tp++;
            b = unary();
            if (b == 0) {
                fail("DIVISION BY ZERO  ERROR");
                return 0;
            }
            if (b == -1)
                v = is_div ? (int)(0u - (unsigned int)v) : 0;
            else
                v = is_div ? v / b : v % b;
        } else {
            break;
        }
    }
    return v;
}

static int add_expr(void)
{
    int v = mul_expr();
    for (;;) {
        skip_ws();
        if (*tp == '+') {
            tp++;
            v = (int)((unsigned int)v + (unsigned int)mul_expr());
        } else if (*tp == '-') {
            tp++;
            v = (int)((unsigned int)v - (unsigned int)mul_expr());
        } else {
            break;
        }
    }
    return v;
}

static int cmp_expr(void)
{
    int a;
    char c, d;
    if (str_start())
        return str_cmp_expr();
    a = add_expr();
    skip_ws();
    c = tp[0];
    d = c ? tp[1] : 0;
    if (c == '<' && d == '>') { tp += 2; return a != add_expr() ? -1 : 0; }
    if (c == '<' && d == '=') { tp += 2; return a <= add_expr() ? -1 : 0; }
    if (c == '>' && d == '=') { tp += 2; return a >= add_expr() ? -1 : 0; }
    if (c == '<')             { tp += 1; return a <  add_expr() ? -1 : 0; }
    if (c == '>')             { tp += 1; return a >  add_expr() ? -1 : 0; }
    if (c == '=')             { tp += 1; return a == add_expr() ? -1 : 0; }
    return a;
}

static int not_expr(void)
{
    skip_ws();
    if (kw("NOT"))
        return ~not_expr();
    return cmp_expr();
}

static int and_expr(void)
{
    int v = not_expr();
    for (;;) {
        skip_ws();
        if (kw("AND"))
            v &= not_expr();
        else
            break;
    }
    return v;
}

static int expr(void)
{
    int v = and_expr();
    for (;;) {
        skip_ws();
        if (kw("OR"))
            v |= and_expr();
        else if (kw("XOR"))
            v ^= and_expr();
        else
            break;
    }
    return v;
}

/* ------------------------------------------------------------------ */
/* programa almacenado                                                 */
/* ------------------------------------------------------------------ */

static int find_line(int n)
{
    int lo = 0, hi = nlines - 1, i;
    while (lo <= hi) {                          /* store_line las guarda ordenadas: busqueda binaria */
        int m = (lo + hi) / 2;
        if (prog[m].num == n) return m;
        if (prog[m].num < n) lo = m + 1; else hi = m - 1;
    }
    for (i = 0; i < nlines; i++)                /* por si algo las dejo desordenadas: como antes */
        if (prog[i].num == n)
            return i;
    return -1;
}

static void store_line(int n, const char *text)
{
    int i, j, len = 0;

    while (text[len])
        len++;

    for (i = 0; i < nlines && prog[i].num < n; i++)
        ;
    if (i < nlines && prog[i].num == n) {
        if (len == 0) {                         /* borrar */
            for (j = i; j < nlines - 1; j++)
                prog[j] = prog[j + 1];
            nlines--;
            return;
        }
    } else {
        if (len == 0)
            return;
        if (nlines >= MAX_LINES) {
            puts_("?OUT OF MEMORY  ERROR\n");
            return;
        }
        for (j = nlines; j > i; j--)
            prog[j] = prog[j - 1];
        nlines++;
        prog[i].num = n;
    }
    for (j = 0; j < len && j < LINE_LEN - 1; j++)
        prog[i].text[j] = text[j];
    prog[i].text[j] = 0;
}

/* Copia src a dst en mayusculas (salvo lo que este entre comillas) */
static void normalize(char *dst, const char *src)
{
    int inq = 0;
    int n = 0;
    while (*src && n < LINE_LEN - 1) {
        char c = *src++;
        if (c == '"')
            inq = !inq;
        dst[n++] = inq ? c : up(c);
    }
    dst[n] = 0;
}

/* ------------------------------------------------------------------ */
/* sentencias                                                          */
/* ------------------------------------------------------------------ */

static void exec_statement(void);

static void skip_rest(void)
{
    while (*tp)
        tp++;
}

static void do_goto(int n)
{
    int i = find_line(n);
    if (i < 0) {
        fail("UNDEF'D STATEMENT  ERROR");
        return;
    }
    pc = i;
    tp = prog[i].text;
    jumped = 1;
}

static void st_print(void)
{
    int nl = 1;
    for (;;) {
        skip_ws();
        if (*tp == 0 || *tp == ':')
            break;
        if (str_start()) {
            char t[STR_MAX + 1];
            sexpr(t);
            if (err)
                return;
            skip_ws();
            if (*tp == '=' || *tp == '<' || *tp == '>') {   /* PRINT A$="X" */
                int v = str_rel(t);
                if (err)
                    return;
                if (v >= 0)
                    plat_putc(' ');
                print_int(v);
                plat_putc(' ');
            } else {
                puts_(t);
            }
        } else {
            int v = expr();
            if (err)
                return;
            if (v >= 0)                     /* como QBasic: espacio inicial y final */
                plat_putc(' ');
            print_int(v);
            plat_putc(' ');
        }
        nl = 1;
        skip_ws();
        if (*tp == ';') {
            tp++;
            nl = 0;
        } else if (*tp == ',') {
            tp++;
            nl = 0;
            do {
                plat_putc(' ');
            } while (plat_col() % 8);
        } else {
            break;
        }
    }
    if (nl)
        plat_putc('\n');
}

static void st_let(void)
{
    int i, v;
    skip_ws();
    if (!is_alpha(*tp)) {
        fail("SYNTAX  ERROR");
        return;
    }
    i = up(*tp) - 'A';
    tp++;
    if (*tp == '$') {                           /* A$ = expresion de cadena */
        char t[STR_MAX + 1];
        tp++;
        skip_ws();
        if (*tp != '=') {
            fail("SYNTAX  ERROR");
            return;
        }
        tp++;
        sexpr(t);
        if (!err) {
            int k;
            for (k = 0; t[k]; k++)
                svars[i][k] = t[k];
            svars[i][k] = 0;
        }
        return;
    }
    skip_ws();
    if (*tp != '=') {
        fail("SYNTAX  ERROR");
        return;
    }
    tp++;
    v = expr();
    if (!err)
        vars[i] = v;
}

static void st_if(void)
{
    int v = expr();
    if (err)
        return;
    skip_ws();
    if (kw("THEN")) {
        skip_ws();
        if (!v) {
            skip_rest();
            return;
        }
        if (is_digit(*tp))
            do_goto(expr());
        else
            exec_statement();
    } else if (kw("GOTO")) {
        if (!v) {
            skip_rest();
            return;
        }
        do_goto(expr());
    } else {
        fail("SYNTAX  ERROR");
    }
}

static void st_gosub(void)
{
    int n = expr();
    if (err)
        return;
    if (gsp >= GOSUB_MAX) {
        fail("OUT OF MEMORY  ERROR");
        return;
    }
    gstack[gsp].pc = pc;
    gstack[gsp].tp = tp;
    gsp++;
    do_goto(n);
}

static void st_return(void)
{
    if (gsp == 0) {
        fail("RETURN WITHOUT GOSUB  ERROR");
        return;
    }
    gsp--;
    pc = gstack[gsp].pc;
    tp = gstack[gsp].tp;
    jumped = 1;
}

static void st_for(void)
{
    int var, start, limit, step = 1, i;

    skip_ws();
    if (!is_alpha(*tp)) {
        fail("SYNTAX  ERROR");
        return;
    }
    var = up(*tp) - 'A';
    tp++;
    skip_ws();
    if (*tp != '=') {
        fail("SYNTAX  ERROR");
        return;
    }
    tp++;
    start = expr();
    skip_ws();
    if (!kw("TO")) {
        fail("SYNTAX  ERROR");
        return;
    }
    limit = expr();
    skip_ws();
    if (kw("STEP"))
        step = expr();
    if (err)
        return;

    vars[var] = start;
    for (i = 0; i < fsp; i++)               /* reemplaza un FOR previo de la misma variable */
        if (fstack[i].var == var) {
            fsp = i;
            break;
        }
    if (fsp >= FOR_MAX) {
        fail("OUT OF MEMORY  ERROR");
        return;
    }
    fstack[fsp].var = var;
    fstack[fsp].limit = limit;
    fstack[fsp].step = step;
    fstack[fsp].pc = pc;
    fstack[fsp].tp = tp;
    fsp++;
}

static void st_next(void)
{
    int v = -1, i;
    struct fframe *f;

    skip_ws();
    if (is_alpha(*tp)) {
        v = up(*tp) - 'A';
        tp++;
    }
    if (fsp == 0) {
        fail("NEXT WITHOUT FOR  ERROR");
        return;
    }
    if (v >= 0) {
        for (i = fsp - 1; i >= 0; i--)
            if (fstack[i].var == v)
                break;
        if (i < 0) {
            fail("NEXT WITHOUT FOR  ERROR");
            return;
        }
        fsp = i + 1;
    }
    f = &fstack[fsp - 1];
    vars[f->var] = (int)((unsigned int)vars[f->var] + (unsigned int)f->step);
    if (f->step >= 0 ? vars[f->var] <= f->limit : vars[f->var] >= f->limit) {
        pc = f->pc;
        tp = f->tp;
        jumped = 1;
    } else {
        fsp--;
    }
}

static int parse_int(const char *s, int *out)
{
    int neg = 0, v = 0, digits = 0;
    while (*s == ' ')
        s++;
    if (*s == '-') {
        neg = 1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (is_digit(*s)) {
        v = (int)((unsigned int)v * 10u + (unsigned int)(*s - '0'));
        s++;
        digits++;
    }
    while (*s == ' ')
        s++;
    if (!digits || *s)
        return 0;
    *out = neg ? (int)(0u - (unsigned int)v) : v;
    return 1;
}

static void st_input(void)
{
    char buf[LINE_LEN];
    int i, v;

    skip_ws();
    if (*tp == '"') {
        tp++;
        while (*tp && *tp != '"')
            plat_putc(*tp++);
        if (*tp == '"')
            tp++;
        skip_ws();
        if (*tp == ';' || *tp == ',')
            tp++;
    }
    for (;;) {
        skip_ws();
        if (!is_alpha(*tp)) {
            fail("SYNTAX  ERROR");
            return;
        }
        i = up(*tp) - 'A';
        tp++;
        if (*tp == '$') {                       /* INPUT A$ */
            tp++;
            puts_("? ");
            plat_readline(svars[i], STR_MAX + 1);
            skip_ws();
            if (*tp == ',') {
                tp++;
                continue;
            }
            break;
        }
        for (;;) {
            puts_("? ");
            plat_readline(buf, LINE_LEN);
            if (parse_int(buf, &v))
                break;
            puts_("?REDO FROM START\n");
        }
        vars[i] = v;
        skip_ws();
        if (*tp == ',')
            tp++;
        else
            break;
    }
}

static void st_poke(void)
{
    int a, v;
    a = expr();
    skip_ws();
    if (*tp != ',') {
        fail("SYNTAX  ERROR");
        return;
    }
    tp++;
    v = expr();
    if (!err)
        plat_poke((unsigned int)a, v);
}


/* ------------------------------------------------------------------ */
/* graficos y sonido                                                   */
/* ------------------------------------------------------------------ */

static int get_args(int *v, int min, int max)
{
    int n = 0;
    for (;;) {
        v[n++] = expr();
        if (err)
            return 0;
        skip_ws();
        if (*tp == ',' && n < max)
            tp++;
        else
            break;
    }
    if (n < min) {
        fail("SYNTAX  ERROR");
        return 0;
    }
    return n;
}

static int clamp16(int v)
{
    return v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
}

static int need_gfx(void)
{
    if (plat_gfx_w() > 0)
        return 1;
    fail("NO GRAPHICS MODE  ERROR");
    return 0;
}

static void gline(int x0, int y0, int x1, int y1, int c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1;
    int e = dx + dy, e2;

    for (;;) {
        plat_plot(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

static void st_plot(void)
{
    int v[3];
    int n = get_args(v, 2, 3);
    if (n && need_gfx())
        plat_plot(clamp16(v[0]), clamp16(v[1]), n > 2 ? v[2] : -1);
}

static void st_line(void)
{
    int v[5];
    int n = get_args(v, 4, 5);
    if (n && need_gfx())
        gline(clamp16(v[0]), clamp16(v[1]), clamp16(v[2]), clamp16(v[3]), n > 4 ? v[4] : -1);
}

static void st_box(void)
{
    int v[6], c, n = get_args(v, 4, 6);
    int x0, y0, x1, y1, t, y;

    if (!n || !need_gfx())
        return;
    c = n > 4 ? v[4] : -1;
    x0 = clamp16(v[0]); y0 = clamp16(v[1]);
    x1 = clamp16(v[2]); y1 = clamp16(v[3]);
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if (n > 5 && v[5]) {                        /* relleno */
        for (y = y0; y <= y1; y++)
            plat_hline(x0, x1, y, c);
        return;
    }
    plat_hline(x0, x1, y0, c);
    plat_hline(x0, x1, y1, c);
    gline(x0, y0, x0, y1, c);
    gline(x1, y0, x1, y1, c);
}

static void st_circle(void)
{
    int v[4], c, n = get_args(v, 3, 4);
    int cx, cy, r, x, y, d;

    if (!n || !need_gfx())
        return;
    if (v[2] < 0) {
        fail("ILLEGAL QUANTITY  ERROR");
        return;
    }
    c = n > 3 ? v[3] : -1;
    cx = clamp16(v[0]); cy = clamp16(v[1]);
    r = v[2] > 32767 ? 32767 : v[2];
    x = r; y = 0; d = 1 - r;
    while (x >= y) {
        plat_plot(cx + x, cy + y, c); plat_plot(cx - x, cy + y, c);
        plat_plot(cx + x, cy - y, c); plat_plot(cx - x, cy - y, c);
        plat_plot(cx + y, cy + x, c); plat_plot(cx - y, cy + x, c);
        plat_plot(cx + y, cy - x, c); plat_plot(cx - y, cy - x, c);
        y++;
        if (d < 0) {
            d += 2 * y + 1;
        } else {
            x--;
            d += 2 * (y - x) + 1;
        }
    }
}

/* BEEP [milisegundos [, hz]]   (hz = 0: silencio) */
static void st_beep(void)
{
    int ms = 200, hz = 880;

    skip_ws();
    if (*tp && *tp != ':') {
        ms = expr();
        skip_ws();
        if (*tp == ',') {
            tp++;
            hz = expr();
        }
    }
    if (err)
        return;
    if (ms < 0 || hz < 0 || hz > 20000) {
        fail("ILLEGAL QUANTITY  ERROR");
        return;
    }
    plat_beep(ms, hz);
}

static void st_sleep(void)
{
    int ms = expr();
    if (err)
        return;
    if (ms < 0) {
        fail("ILLEGAL QUANTITY  ERROR");
        return;
    }
    plat_sleep(ms);
}


/* ------------------------------------------------------------------ */
/* SOUND, CD de audio, escritorio y modulos de /SYS                     */
/* ------------------------------------------------------------------ */

#define SND_SINE     0
#define SND_SQUARE   1
#define SND_TRIANGLE 2
#define SND_SAW      3
#define SND_KICK     4
#define SND_HIHAT    5
#define SND_SNARE    6
#define SND_DRUMKIT  7
#define SND_OFF      8

/* SOUND onda,hz,ms | KICK,hz,ms | SNARE,hz,ms | HIHAT,ms | DRUMKIT,hz,tipo,ms | OFF */
static void st_sound(void)
{
    int kind = -1, a[3], n = 0, hz = 0, arg = 0, ms = 0;

    skip_ws();
    if (kw("SINE") || kw("SENO") || kw("SENOIDAL") || kw("SIN"))      kind = SND_SINE;
    else if (kw("SQUARE") || kw("CUADRADA"))                          kind = SND_SQUARE;
    else if (kw("TRIANGLE") || kw("TRIANGULE") || kw("TRIANGULO"))    kind = SND_TRIANGLE;
    else if (kw("SAW") || kw("SIERRA"))                               kind = SND_SAW;
    else if (kw("KICK") || kw("BOMBO"))                               kind = SND_KICK;
    else if (kw("HIHAT") || kw("CHARLES"))                            kind = SND_HIHAT;
    else if (kw("SNARE") || kw("CAJA"))                               kind = SND_SNARE;
    else if (kw("DRUMKIT") || kw("BATERIA"))                          kind = SND_DRUMKIT;
    else if (kw("OFF"))                                               kind = SND_OFF;
    if (kind < 0) {
        fail("SYNTAX  ERROR");
        return;
    }
    skip_ws();
    while (kind != SND_OFF && *tp == ',' && n < 3) {
        tp++;
        a[n++] = expr();
        if (err)
            return;
        skip_ws();
    }
    switch (kind) {
    case SND_HIHAT:    if (n == 1) ms = a[0]; else if (n >= 2) { hz = a[0]; ms = a[1]; } break;
    case SND_DRUMKIT:  if (n > 0) hz = a[0]; if (n > 1) arg = a[1]; if (n > 2) ms = a[2]; break;
    case SND_OFF:      break;
    default:           if (n > 0) hz = a[0]; if (n > 1) ms = a[1]; break;
    }
    if (hz < 0 || hz > 20000 || ms < 0 || arg < 0) {
        fail("ILLEGAL QUANTITY  ERROR");
        return;
    }
    if (!plat_sound(kind, hz, arg, ms) && kind <= SND_SAW && hz > 0)
        plat_beep(ms ? ms : 200, hz);           /* sin tarjeta de sonido: altavoz del PC */
}

static void cd_fail(int r)
{
    if (r == -1)       fail("NO CD DRIVE  ERROR");
    else if (r == -2)  fail("NO DISC  ERROR");
    else if (r == -3)  fail("NO SUCH TRACK  ERROR");
    else if (r == -4)  fail("DATA TRACK  ERROR");
    else if (r == -5)  fail("NO SOUND CARD  ERROR");
    else               fail("DISC READ  ERROR");
}

static void st_cdtoc(void)
{
    char ln[48];
    int i, r;

    for (i = 0;; i++) {
        r = plat_cd_toc(i, ln);
        if (r < 0) {
            cd_fail(r);
            return;
        }
        if (!r)
            break;
        puts_(ln);
        plat_putc('\n');
    }
    if (i == 0)
        puts_("EMPTY DISC\n");
}

static void st_cdplay(void)
{
    int track = 0, r;
    skip_ws();
    if (*tp && *tp != ':') {
        track = expr();
        if (err)
            return;
    }
    r = plat_cd_play(track);
    if (r)
        cd_fail(r);
}

static void st_cdstat(void)
{
    int t, s;
    if (!plat_cd_status(&t, &s)) {
        puts_("STOPPED\n");
        return;
    }
    puts_("PLAYING TRACK ");
    print_int(t);
    puts_("  ");
    print_int(s / 60);
    plat_putc(':');
    if (s % 60 < 10)
        plat_putc('0');
    print_int(s % 60);
    plat_putc('\n');
}

static void exec_fail(int r)
{
    if (r == -1)       fail("FILE NOT FOUND  ERROR");
    else if (r == -3)  fail("FILE TOO LARGE  ERROR");
    else if (r == -4)  fail("DESKTOP ALREADY OPEN  ERROR");
    else if (r == -5)  fail("OUT OF MEMORY  ERROR");
    else if (r == -6)  fail("PROGRAM AREA IN USE  ERROR");   /* otro programa de los de antes tiene 0x9000000 */
    else               fail("BAD MODULE  ERROR");
}

static int get_spec(void);
static char spec[STR_MAX + 1];

char net_args[160];                       /* argumento de NET "..." (lo lee el modulo) */

/* IRB / RUBY: buscan el paquete RUBY de la tienda (/APPS/IRB.BIN, /APPS/MRUBY.BIN) en los discos de siempre */
#define RB_BUSY (-4)                            /* MODERR_BUSY (module.h): el escritorio esta abierto */
static void ruby_cmd(int irb)
{
    static const char *const dsk[] = { "HD0.1:", "HD1.1:", "HD2.1:", "USB0.1:", "USB1.1:" };
    char file[40];
    int r = -1, i, j, k;
    net_args[0] = 0;
    skip_ws();
    if (irb == 2) {                             /* BCC "hola.c -o HOLA.BIN": el compilador de C, como bos-gcc */
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        for (k = 0; k < (int)(sizeof dsk / sizeof dsk[0]) && r < 0; k++) {
            const char *d = dsk[k], *f = "/APPS/BCC.BIN";
            for (i = 0; d[i]; i++) file[i] = d[i];
            for (j = 0; f[j]; j++) file[i + j] = f[j];
            file[i + j] = 0;
            r = plat_runbin(file);
            if (r == RB_BUSY || r == -6) break;
        }
        if (r == RB_BUSY || r == -6)
            exec_fail(r);
        else if (r < 0)
            puts_("NO ENCUENTRO /APPS/BCC.BIN (VIENE CON EL SISTEMA; SI LO BORRASTE, BAJALO CON PKG)\n");
        return;
    }
    if (!irb && *tp == '"') {
        if (!get_spec())
            return;
        for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
            net_args[i] = spec[i];
        net_args[i] = 0;
    }
    for (k = 0; k < (int)(sizeof dsk / sizeof dsk[0]) && r < 0; k++) {
        const char *d = dsk[k], *f = irb ? "/APPS/IRB.BIN" : "/APPS/MRUBY.BIN";
        for (i = 0; d[i]; i++) file[i] = d[i];
        for (j = 0; f[j]; j++) file[i + j] = f[j];
        file[i + j] = 0;
        r = plat_runbin(file);
        if (r == RB_BUSY || r == -6) break;
    }
    if (r == RB_BUSY)
        puts_("IRB.BIN/MRUBY.BIN ES DE LOS DE ANTES (SIN REUBICAR): ACTUALIZA RUBY CON PKG, O USALO EN LA CONSOLA\n");
    else if (r == -6)
        exec_fail(r);
    else if (r < 0)
        puts_(irb ? "NO ENCUENTRO /APPS/IRB.BIN: INSTALA RUBY CON PKG\n" : "NO ENCUENTRO /APPS/MRUBY.BIN: INSTALA RUBY CON PKG\n");
}

static void st_exec(void)
{
    int r;
    if (!get_spec())
        return;
    r = plat_exec(spec);
    if (r < 0)
        exec_fail(r);
}

/* ---- BMG (BASIC-OS Motor Game, bmg.c): SPRITE, FRAME, HIT(), KEYDOWN() ---- */
static void bmg_fail(int r)
{
    if (r == -3) fail("NO GRAPHICS MODE  ERROR");
    else if (r < 0) fail("ILLEGAL QUANTITY  ERROR");
}

static int stmt_end(void)
{
    skip_ws();
    return *tp == 0 || *tp == ':';
}

static void st_sprite(void)
{
    int v[3];
    skip_ws();
    if (kw("DEF")) {
        int w[4], n = get_args(w, 3, 4);
        char z[2];
        z[0] = (char)(n > 3 ? (w[3] < 1 || w[3] > 4 ? 0 : w[3]) : 1);
        z[1] = 0;
        if (n) bmg_fail(plat_bmg(1, w[0], w[1], w[2], z));
    } else if (kw("ROW")) {
        char t[STR_MAX + 1];
        if (!get_args(v, 2, 2)) return;
        skip_ws();
        if (*tp != ',') { fail("SYNTAX  ERROR"); return; }
        tp++;
        sexpr(t);
        if (!err) bmg_fail(plat_bmg(2, v[0], v[1], 0, t));
    } else if (kw("COPY")) {
        if (get_args(v, 2, 2)) bmg_fail(plat_bmg(5, v[0], v[1], 0, 0));
    } else if (kw("OFF")) {
        if (stmt_end()) plat_bmg(4, -1, 0, 0, 0);
        else if (get_args(v, 1, 1)) bmg_fail(plat_bmg(4, v[0], 0, 0, 0));
    } else if (get_args(v, 3, 3)) {
        bmg_fail(plat_bmg(3, v[0], clamp16(v[1]), clamp16(v[2]), 0));
    }
}

static void st_frame(void)
{
    int fps = 0;
    if (!stmt_end()) fps = expr();
    if (!err) bmg_fail(plat_bmg(6, fps, 0, 0, 0));
}

static void st_locate(void)
{
    int c = expr(), r = 0;
    skip_ws();
    if (*tp == ',') {
        tp++;
        r = expr();
    }
    if (!err)
        plat_locate(c, r);
}


/* ------------------------------------------------------------------ */
/* SAVE / LOAD / DIR / SCRATCH (almacen en la imagen de arranque)       */
/* ------------------------------------------------------------------ */

static char blob[STORE_SLOT_BYTES];
static void clear_state(void);

static void store_fail(int r)
{
    if (r == STORE_ENOENT)      fail("FILE NOT FOUND  ERROR");
    else if (r == STORE_EFULL)  fail("DIRECTORY FULL  ERROR");
    else if (r == STORE_E2BIG)  fail("FILE TOO LARGE  ERROR");
    else                        fail("DEVICE NOT PRESENT  ERROR");
}

/* Lee el nombre (cadena) que sigue al comando */

static int put_num(char *b, int n, int v)
{
    char d[12];
    int i = 0;
    if (v == 0)
        d[i++] = '0';
    while (v > 0) {
        d[i++] = (char)('0' + v % 10);
        v /= 10;
    }
    while (i)
        b[n++] = d[--i];
    return n;
}

static void fs_fail(int r);
static int has_colon(const char *p);
static int get_spec(void);
static void st_save(void)
{
    char name[STORE_NAME_MAX + 1];
    int i, n = 0, r, disk;

    if (!get_spec())
        return;
    disk = has_colon(spec);                     /* SAVE "HD0.1:/JUEGOS/MI JUEGO.BAS": a un disco BFS */
    if (!disk) {
        for (i = 0; i < STORE_NAME_MAX && spec[i]; i++)
            name[i] = spec[i];
        name[i] = 0;
        if (!name[0]) {
            fail("MISSING FILE NAME  ERROR");
            return;
        }
    }
    for (i = 0; i < nlines; i++) {
        const char *p = prog[i].text;
        if (n + 8 + LINE_LEN > STORE_SLOT_BYTES) {
            fail("FILE TOO LARGE  ERROR");
            return;
        }
        n = put_num(blob, n, prog[i].num);
        blob[n++] = ' ';
        while (*p)
            blob[n++] = *p++;
        blob[n++] = '\n';
    }
    puts_("SAVING ");
    puts_(disk ? spec : name);
    plat_putc('\n');
    if (disk) {
        r = fs_write(spec, blob, (unsigned int)n);
        if (r)
            fs_fail(r);
        return;
    }
    r = store_save(name, blob, n);
    if (r)
        store_fail(r);
}

static void fs_fail(int r)
{
    if (r == FS_ENOENT)       fail("FILE NOT FOUND  ERROR");
    else if (r == FS_EFMT)    fail("UNKNOWN FILE SYSTEM  ERROR");
    else if (r == FS_E2BIG)   fail("FILE TOO LARGE  ERROR");
    else if (r == FS_EIO)     fail("DISK READ  ERROR");
    else if (r == FS_EISDIR)  fail("FILE IS A DIRECTORY  ERROR");
    else if (r == FS_EROFS)   fail("READ ONLY DISK  ERROR");
    else if (r == FS_ENOSPC)  fail("DISK FULL  ERROR");
    else if (r == FS_EEXIST)  fail("FILE EXISTS  ERROR");
    else if (r == FS_ENOTEMPTY) fail("DIRECTORY NOT EMPTY  ERROR");
    else if (r == FS_ENAME)   fail("BAD FILE NAME  ERROR");
#ifdef __x86_64__
    else if (r == FS_ENOATTR) fail("ATTRIBUTE NOT FOUND  ERROR");
    else if (r == FS_ENOSUP)  fail("NO ATTRIBUTES ON THIS DISK (SOLO BOSFS)  ERROR");
#endif
    else                      fail("DEVICE NOT PRESENT  ERROR");
}

static char spec[STR_MAX + 1];

static int has_colon(const char *p)
{
    for (; *p; p++)
        if (*p == ':')
            return 1;
    return 0;
}

/* Lee la cadena que sigue al comando en spec. 0 = error */
static int get_spec(void)
{
    skip_ws();
    if (*tp == 0 || *tp == ':') {
        fail("MISSING FILE NAME  ERROR");
        return 0;
    }
    sexpr(spec);
    return !err;
}

static void load_blob(int n)
{
    char ln[LINE_LEN + 8];
    int i, k = 0;

    nlines = 0;
    clear_state();
    for (i = 0; i <= n; i++) {
        if (i == n || blob[i] == '\n') {
            ln[k] = 0;
            if (k)
                basic_exec_line(ln);
            k = 0;
        } else if (blob[i] != '\r' && k < LINE_LEN + 7) {
            ln[k++] = blob[i];
        }
    }
    running = 0;                                /* el programa cargado reemplaza al actual */
}

void basic_load_text(const char *text, int n)
{
    int i;
    if (n > (int)sizeof blob)
        n = (int)sizeof blob;
    for (i = 0; i < n; i++)
        blob[i] = text[i];
    load_blob(n);
}

static void st_load(void)
{
    char name[STORE_NAME_MAX + 1];
    int n, i;
    unsigned int total;

    if (!get_spec())
        return;
    if (!spec[0]) {                             /* LOAD "": el Pong de texto de /SYS */
        const char *d = "SYS:PONG.BAS";
        for (i = 0; d[i]; i++)
            spec[i] = d[i];
        spec[i] = 0;
    }
    if (has_colon(spec)) {                      /* LOAD "HD0:PROG.BAS" */
        n = fs_read(spec, blob, STORE_SLOT_BYTES, &total);
        if (n < 0) {
            fs_fail(n);
            return;
        }
        if (total > STORE_SLOT_BYTES) {
            fail("FILE TOO LARGE  ERROR");
            return;
        }
        puts_("LOADING ");
        puts_(spec);
        plat_putc('\n');
        load_blob(n);
        return;
    }
    for (i = 0; i < STORE_NAME_MAX && spec[i]; i++)
        name[i] = spec[i];
    name[i] = 0;
    n = store_load(name, blob, STORE_SLOT_BYTES);
    if (n < 0) {
        store_fail(n);
        return;
    }
    puts_("LOADING ");
    puts_(name);
    plat_putc('\n');
    load_blob(n);
}

static void st_type(void)
{
    unsigned int total;
    int n, i;

    if (!get_spec())
        return;
    n = fs_read(spec, blob, STORE_SLOT_BYTES, &total);
    if (n < 0) {
        fs_fail(n);
        return;
    }
    for (i = 0; i < n; i++) {
        if (blob[i] != '\r')
            plat_putc(blob[i]);
        if ((i & 255) == 255 && plat_break())
            break;
    }
    if (n && blob[n - 1] != '\n')
        plat_putc('\n');
    if ((unsigned int)n < total)
        puts_("[TRUNCATED]\n");
}

static void dir_cb(const char *name, unsigned int size, int isdir)
{
    if (isdir)
        puts_("  DIR ");
    else {
        print_int((int)size);
        plat_putc(' ');
    }
    plat_putc('"');
    puts_(name);
    puts_("\"\n");
}

/* ~ = la raiz del disco del sistema (la primera unidad que contesta). Las rutas sin unidad ("X", "/BIN", "..") de
 * LS/DIR, CD, MKDIR y RMDIR se resuelven desde la carpeta actual en esa unidad. */
static char sysdrv[8];
static void scopy_(char *d, const char *o) { while ((*d++ = *o++)) ; }
static void nada_cb(const char *n, unsigned int s, int d) { (void)n; (void)s; (void)d; }
static int sys_drive(void)
{
    static const char *const u[] = { "HD0.1:", "HD0:", "HD1.1:", "HD2.1:", "USB0.1:", 0 };
    char t[10];
    int i, k;
    for (i = 0; !sysdrv[0] && u[i]; i++) {
        for (k = 0; u[i][k]; k++) t[k] = u[i][k];
        t[k] = '/'; t[k + 1] = 0;
        if (fs_dir(t, nada_cb) == 0) { t[k] = 0; scopy_(sysdrv, t); }
    }
    return sysdrv[0] != 0;
}

static int rel_spec(char *s)                    /* "X" -> "HD0:/CARPETA/ACTUAL/X" (si ya trae unidad, igual) */
{
    char p[96];
    int k = 0, j;
    if (has_colon(s) || !sys_drive())
        return 0;
    if (s[0] != '/')
        for (j = 0; cwd[j]; j++) p[k++] = cwd[j];
    if (k && p[k - 1] != '/') p[k++] = '/';
    for (j = 0; s[j] && k < 94; j++) p[k++] = s[j];
    p[k] = 0;
    cwd_norm(p);
    scopy_(s, sysdrv);
    for (k = 0; s[k]; k++) ;
    for (j = 0; p[j] && k < STR_MAX; j++) s[k++] = p[j];
    s[k] = 0;
    return 1;
}

static void st_drives(void)
{
    char ln[64];
    int i;
    for (i = 0; plat_drive_line(i, ln); i++) {
        puts_(ln);
        plat_putc('\n');
    }
    if (i == 0)
        puts_("NO DRIVES\n");
}

static void st_dir(int ls)
{
    char name[17];
    int i, len, count = 0;

    skip_ws();
    if ((*tp && *tp != ':') || (ls && sys_drive())) {   /* DIR "HD0:" : una carpeta; LS solo: la actual */
        int r;
        if (*tp && *tp != ':') {
            if (!get_spec())
                return;
        } else
            spec[0] = 0;
        rel_spec(spec);
        puts_("  DIR \"..\"\n");
        r = fs_dir(spec, dir_cb);
        if (r)
            fs_fail(r);
        else {
            unsigned long long fr, tot;
            if (fs_space(spec, &fr, &tot) == 0) {   /* BFS o FAT: espacio libre */
                print_int((int)(fr >> 20));
                puts_(" MB LIBRES DE ");
                print_int((int)(tot >> 20));
                puts_(" (");
                puts_(fs_kind());
                puts_(")\n");
#ifdef __x86_64__
                if (fs_aviso()[0]) { puts_(fs_aviso()); plat_putc('\n'); }
#endif
            }
        }
        return;
    }

    if (store_open()) {
        fail("DEVICE NOT PRESENT  ERROR");
        return;
    }
    for (i = 0; i < STORE_SLOTS; i++)
        if (store_entry(i, name, &len)) {
            print_int(len);
            puts_(" \"");
            puts_(name);
            puts_("\"\n");
            count++;
        }
    print_int(count);
    puts_(" FILES, ");
    print_int(STORE_SLOTS - count);
    puts_(" FREE\n");
}

static void st_scratch(void)
{
    char name[STORE_NAME_MAX + 1];
    int r, i;
    if (!get_spec())
        return;
    if (has_colon(spec)) {                      /* SCRATCH "HD0.1:/ARCHIVO" (o una carpeta vacia) */
        r = fs_remove(spec);
        if (r)
            fs_fail(r);
        return;
    }
    for (i = 0; i < STORE_NAME_MAX && spec[i]; i++)
        name[i] = spec[i];
    name[i] = 0;
    r = store_delete(name);
    if (r)
        store_fail(r);
}

/* MKDIR "HD0.1:/CARPETA" */
static void st_mkdir(void)
{
    int r;
    if (!get_spec())
        return;
    rel_spec(spec);
    if ((r = fs_mkdir(spec)))
        fs_fail(r);
}

/* MV "HD0.1:/A", "HD0.1:/B"  (renombrar o mover dentro del mismo disco)
 * CP "HD0.1:/A", "HD0.1:/B"  (copiar; el origen puede ser de cualquier disco, el destino BFS) */
static void st_mv_cp(int copy)
{
    char from[STR_MAX + 1];
    int r, i;
    if (!get_spec())
        return;
    for (i = 0; spec[i]; i++) from[i] = spec[i];
    from[i] = 0;
    skip_ws();
    if (*tp != ',') {
        fail("SYNTAX  ERROR");
        return;
    }
    tp++;
    if (!get_spec())
        return;
    r = copy ? plat_copy(from, spec) : fs_rename(from, spec);
    if (r)
        fs_fail(r);
}

#ifdef __x86_64__
/* ATTR "ARCHIVO"  /  ATTR "ARCHIVO","NOMBRE"  /  ATTR "ARCHIVO","NOMBRE","VALOR" ("" lo quita)    FIND "NOMBRE[=VALOR]" */
static void ver_buf(int r, int nl)
{
    int i;
    if (r < 0) { fs_fail(r); return; }
    for (i = 0; i < r && i < STORE_SLOT_BYTES && !plat_break(); i++) plat_putc(blob[i]);
    if (nl) plat_putc('\n');
    if (r > STORE_SLOT_BYTES) puts_("...\n");
}
static int coma(void) { skip_ws(); if (*tp != ',') return 0; tp++; return 1; }
static void st_attr(int find)
{
    char f[STR_MAX + 1], nom[STR_MAX + 1];
    int i, r;
    if (!get_spec()) return;
    if (find) {
        scopy_(nom, spec);
        spec[0] = 0;
        rel_spec(spec);
        r = fs_attr(FSOP_FIND, spec, nom, blob, STORE_SLOT_BYTES);
        ver_buf(r, 0);
        if (!r) puts_("NINGUNO\n");
        return;
    }
    rel_spec(spec);
    scopy_(f, spec);
    if (!coma()) { ver_buf(fs_attr(FSOP_ATTR_LIST, f, 0, blob, STORE_SLOT_BYTES), 0); return; }
    if (!get_spec()) return;
    scopy_(nom, spec);
    if (!coma()) { ver_buf(fs_attr(FSOP_ATTR_GET, f, nom, blob, STORE_SLOT_BYTES), 1); return; }
    if (!get_spec()) return;
    for (i = 0; spec[i]; i++) ;
    if ((r = fs_attr(FSOP_ATTR_SET, f, nom, spec, i))) fs_fail(r);
}
#endif

static void st_list(void)
{
    int i;
    for (i = 0; i < nlines; i++) {
        print_int(prog[i].num);
        plat_putc(' ');
        puts_(prog[i].text);
        plat_putc('\n');
        if (plat_break())
            break;
    }
}

static void clear_state(void)
{
    int i;
    for (i = 0; i < 26; i++) {
        vars[i] = 0;
        svars[i][0] = 0;
    }
    gsp = 0;
    fsp = 0;
}

static void st_run(void)
{
    int n = -1;
    skip_ws();
    if (is_digit(*tp))
        n = expr();
    clear_state();
    plat_bmg(0, 0, 0, 0, 0);                /* RUN: sin sprites de la corrida anterior */
    if (n >= 0) {
        do_goto(n);
        return;
    }
    if (nlines == 0) {
        running = 0;
        return;
    }
    pc = 0;
    tp = prog[0].text;
    jumped = 1;
}

static void st_help(void)
{
    puts_("COMMANDS: RUN LIST NEW CLS REBOOT\n");
    puts_("PRINT LET IF/THEN GOTO GOSUB RETURN\n");
    puts_("FOR/TO/STEP NEXT INPUT REM END STOP\n");
    puts_("COLOR FG,BG  POKE ADDR,VAL  SLEEP MS\n");
    puts_("PLOT X,Y[,C]  LINE X1,Y1,X2,Y2[,C]\n");
    puts_("BOX X1,Y1,X2,Y2[,C[,FILL]]  CIRCLE X,Y,R[,C]\n");
    puts_("BEEP [MS[,HZ]]  AUDIO  XMAX YMAX (PIXELS)\n");
    puts_("BMG: SPRITE DEF N,W,H[,ZOOM]  SPRITE ROW N,Y,\"0F.\"  SPRITE N,X,Y\n");
    puts_("SPRITE OFF [N]  SPRITE COPY A,B  FRAME [FPS]  HIT(A,B)  KEYDOWN(K)\n");
    puts_("SAVE \"N\"  LOAD \"N\"  DIR  SCRATCH \"N\"\n");
    puts_("DRIVES  DIR \"HD0:\"  TYPE \"HD0:F.TXT\"  LOAD \"HD0:F.BAS\"\n");
    puts_("DISCO: SAVE \"HD0.1:/X.BAS\"  MKDIR  CP \"A\",\"B\"  MV  SCRATCH \"HD0.1:/X\"\n");
#ifdef __x86_64__
    puts_("BOSFS: ATTR \"F\"[,\"NOMBRE\"[,\"VALOR\"]]  FIND \"NOMBRE=VALOR\"\n");
#endif
    puts_("SOUND SINE|SQUARE|TRIANGLE|SAW,HZ,MS\n");
    puts_("SOUND KICK|SNARE,HZ,MS  HIHAT,MS  OFF\n");
    puts_("SOUND DRUMKIT,HZ,KIT(0-3),MS  SNDWAIT\n");
    puts_("CDTOC CDPLAY [N] CDSTOP CDEJECT CDSTAT\n");
    puts_("IRB  RUBY \"X.RB\"  DESKTOP  YAAI  BASHTERM  BN  BNM  PKG  FORO  IA  KEYB  LETRA  MONITOR  RAM  TAREAS  NUCLEOS  INSTALL  EDITOR \"X.C\"  PLAY \"X.BVC\"  SAY \"TEXTO\"  EXEC \"X.APP\"  RUN3 \"X.ELF\"  NPA  LOAD \"\" = PONG\n");
    puts_("RED: BN = LA PILA PROPIA  BNM = BN Y, SI NO, IPXE DE RESERVA  NET = CONSOLA DE IPXE (DIAGNOSTICO)\n");
    puts_("SECRETOS: EEGS = LA PANTALLA DE LA B CON TODOS SUS MENSAJES (EEGS LISTA = ESCRITOS)\n");
    puts_("RING 3 = ABRE EL BASIC DE ANILLO 3 EN SU PROPIA CONSOLA.  F1 = ANILLO 0   F2 = ANILLO 3\n");
    puts_("LOCATE COL,ROW  (TEXT CURSOR)\n");
    puts_("UNIX = LS CAT RM CLEAR MAN... (ATAJOS PARA LINUX)\n");
    puts_("PCI = LIST PCI DEVICES\n");
    puts_("MOUSE: DRAG=COPY  RIGHT/MIDDLE=PASTE\n");
    puts_("MOUSEX MOUSEY MOUSEB (1=L 2=R 4=M)\n");
    puts_("ABS SGN SQR RND PEEK FRE LEN ASC VAL\n");
    puts_("A$-Z$ CHR$ STR$ LEFT$ RIGHT$ MID$ INKEY$\n");
    puts_("AND OR XOR NOT MOD   ESC = BREAK\n");
    puts_("POKE 53280,C BORDER  53281,C BACKGROUND\n");
    puts_("POKE 646,C TEXT COLOR (C64 COLORS 0-15)\n");
}

/* ---- atajos para quien viene de UNIX/Linux: LS, CAT, RM, CLEAR, MAN y pistas para el resto ----
 * Aceptan el argumento sin comillas (LS HD0.1:  CAT HD0.1:LEEME.TXT): se le ponen las comillas y se llama al
 * comando de BASIC de verdad. Sin comillas el argumento llega hasta el final de la linea (o hasta " :"). */
static char alias_buf[LINE_LEN + 2];

static const char *alias_quote(void)             /* devuelve donde sigue la linea despues del argumento */
{
    const char *rest;
    int n = 0;
    skip_ws();
    if (*tp == '"' || *tp == 0 || *tp == ':')
        return 0;                                /* ya trae comillas, o no hay argumento */
    alias_buf[n++] = '"';
    while (*tp && n < LINE_LEN - 1) {            /* el ':' es parte de HD0.1:...; separa solo " :" */
        if (tp[0] == ' ' && tp[1] == ':')
            break;
        alias_buf[n++] = *tp++;
    }
    while (n > 1 && alias_buf[n - 1] == ' ')
        n--;
    alias_buf[n++] = '"';
    alias_buf[n] = 0;
    rest = tp;
    tp = alias_buf;
    return rest;
}

static void unix_hint(const char *cmd, const char *what)
{
    puts_("?");
    puts_(cmd);
    puts_(": ");
    puts_(what);
    plat_putc('\n');
}

static const char *unix_last;
static int unix_word(void)                       /* comandos de UNIX que no existen aqui */
{
    static const char *const w[] = { "TOUCH", "CD", "PWD", "NANO", "VI", "VIM",
                                     "EXIT", "CHMOD", "GREP", "ECHO", 0 };
    int i;
    for (i = 0; w[i]; i++)
        if (kw(w[i])) { unix_last = w[i]; return 1; }
    return 0;
}

static void st_unix_table(void)
{
#ifndef __x86_64__                               /* 32 bits va al limite: la tabla completa esta en el README */
    puts_("LS=DIR  CAT=TYPE  RM=SCRATCH  CP MV MKDIR RMDIR CD PWD  CLEAR=CLS  MAN=HELP  DF=DRIVES\n");
#else
    puts_("UNIX/LINUX        PC BASIC\n");
    puts_("LS [CARPETA]      DIR [\"HD0.1:\"]   (LS SOLO: LA CARPETA ACTUAL)\n");
    puts_("CAT ARCHIVO       TYPE \"HD0.1:ARCHIVO\"\n");
    puts_("RM NOMBRE         SCRATCH \"NOMBRE\" (SAVE) O \"HD0.1:/ARCHIVO\" (BFS)\n");
    puts_("CP A B            CP \"HD0.1:/A\",\"HD0.1:/B\"\n");
    puts_("MV A B            MV \"HD0.1:/A\",\"HD0.1:/B\"\n");
    puts_("MKDIR X           MKDIR X  (EN LA CARPETA ACTUAL; RMDIR PARA BORRARLA)\n");
    puts_("CLEAR             CLS\n");
    puts_("MAN               HELP\n");
    puts_("./PROG.BAS        LOAD \"HD0.1:PROG.BAS\" Y LUEGO RUN\n");
    puts_("LSBLK / DF        DRIVES\n");
    puts_("LSPCI             PCI\n");
    puts_("CD X / CD ..      CD X  (~ = LA RAIZ DEL DISCO DEL SISTEMA, ~/DESKTOP = EL ESCRITORIO)\n");
#endif
}

static void exec_statement(void)
{
    skip_ws();
    if (*tp == 0 || *tp == ':')
        return;

    if (is_alpha(tp[0]) && !is_alpha(tp[1])) {
        st_let();                           /* A=..., A$=...: una letra sola nunca es un comando */
    } else if (up(tp[0]) == 'R' && up(tp[1]) == 'E' && up(tp[2]) == 'M') {
        skip_rest();                        /* REM (tambien REMARK, etc.) */
    } else if (*tp == '\'') {
        skip_rest();
    } else if (kw("PRINT")) {
        st_print();
    } else if (*tp == '?') {
        tp++;
        st_print();
    } else if (kw("LET")) {
        st_let();
    } else if (kw("IF")) {
        st_if();
    } else if (kw("GOTO")) {
        int n = expr();
        if (!err)
            do_goto(n);
    } else if (kw("GOSUB")) {
        st_gosub();
    } else if (kw("RETURN")) {
        st_return();
    } else if (kw("FOR")) {
        st_for();
    } else if (kw("NEXT")) {
        st_next();
    } else if (kw("END")) {
        running = 0;
    } else if (kw("STOP")) {
        puts_("BREAK");
        if (pc >= 0) {
            puts_(" IN ");
            print_int(prog[pc].num);
        }
        plat_putc('\n');
        running = 0;
    } else if (kw("INPUT")) {
        st_input();
    } else if (kw("CLS")) {
        plat_clear();
    } else if (kw("EEGS") || kw("EGGS")) {
        /* Los mensajes de la pantalla de carga, los 43. En el arranque la bandera solo da tiempo a cinco
         * (uno fijo y cuatro al azar), asi que casi ninguno los lee nadie. Con una palabra detras (EEGS LISTA)
         * salen escritos en la terminal en vez de con la bandera. */
        int lista = 0, i;
        skip_ws();
        if (*tp && *tp != ':') { lista = 1; while (*tp && *tp != ':') tp++; }
        if (!lista) {
            int n = plat_eegs();
            if (n > 0) return;                      /* ya los mostro con la bandera */
            if (n < 0) puts_("EEGS: PIDELO EN LA CONSOLA DEL SISTEMA (AQUI NO HAY BANDERA)\n");
            /* n == 0: sin pantalla grafica, se listan abajo */
        }
        for (i = 0; ; i++) {
            const char *m = plat_eegs_msg(i);
            if (!m) break;
            print_int(i);
            puts_("  ");
            puts_(m);
            puts_("\n");
            if (plat_break()) break;
        }
        if (!i) puts_("EEGS: NO HAY MENSAJES AQUI\n");
    } else if (kw("TEMA")) {
        char nom[24];
        int tot;
        skip_ws();
        if (!*tp || *tp == ':') {                       /* TEMA solo: decir cual esta puesto */
            tot = plat_tema(-1, nom, sizeof nom);
            puts_("TEMA ");
            puts_(nom);
            puts_("  (HAY ");
            print_int(tot);
            puts_(", DE 0 A ");
            print_int(tot - 1);
            puts_(")\n");
        } else {
            int n = (int)expr();
            if (plat_tema(n, nom, sizeof nom) < 0) {
                fail("ILLEGAL QUANTITY  ERROR");
                return;
            }
            puts_("TEMA ");
            print_int(n);
            puts_(" ");
            puts_(nom);
            puts_("\n");
        }
    } else if (kw("COLOR")) {
        int fg = expr(), bg = 0;
        skip_ws();
        if (*tp == ',') {
            tp++;
            bg = expr();
        }
        if (!err)
            plat_color(fg, bg);
    } else if (kw("SAVE")) {
        st_save();
    } else if (kw("LOAD")) {
        st_load();
    } else if (kw("DIR") || kw("DIRECTORY") || kw("CATALOG")) {
        st_dir(0);
    } else if (kw("TYPE")) {
        st_type();
    } else if (kw("LS")) {
        const char *rest = alias_quote();
        st_dir(1);
        if (rest && !err) tp = rest;
    } else if (kw("CAT") || kw("MORE") || kw("LESS")) {
        const char *rest = alias_quote();
        st_type();
        if (rest && !err) tp = rest;
    } else if (kw("RM")) {
        const char *rest = alias_quote();
        st_scratch();
        if (rest && !err) tp = rest;
    } else if (kw("CD") || kw("CHDIR")) {       /* CD, CD .., CD /BIN, CD CARPETA, CD ~ */
        char nueva[96];
        const char *arg;
        int i = 0;
        skip_ws();
        arg = tp;
        if (!*arg || *arg == ':' || *arg == '~') {      /* CD solo, o CD ~: a la raiz */
            cwd[0] = '/'; cwd[1] = 0;
            while (*tp && *tp != ':') tp++;
        } else {
            if (*arg == '"') {                          /* CD "RUTA CON ESPACIOS" */
                arg++;
                while (arg[i] && arg[i] != '"' && i < (int)sizeof nueva - 2) i++;
            } else {
                while (arg[i] && arg[i] != ' ' && arg[i] != ':' && i < (int)sizeof nueva - 2) i++;
            }
            {
                int k = 0, j;
                if (arg[0] != '/') {                    /* relativa: se pega a la actual */
                    for (j = 0; cwd[j] && k < (int)sizeof nueva - 2; j++) nueva[k++] = cwd[j];
                    if (k && nueva[k - 1] != '/') nueva[k++] = '/';
                }
                for (j = 0; j < i && k < (int)sizeof nueva - 1; j++) nueva[k++] = arg[j];
                nueva[k] = 0;
            }
            cwd_norm(nueva);
            if (sys_drive()) {                          /* que exista: la busca en el disco del sistema */
                char t[STR_MAX + 1];
                scopy_(t, nueva);
                rel_spec(t);
                if (fs_dir(t, nada_cb)) { fail("?NO EXISTE ESA CARPETA"); return; }
            }
            { int k = 0; while (nueva[k]) { cwd[k] = nueva[k]; k++; } cwd[k] = 0; }
            tp = arg + i + (*tp == '"' ? 1 : 0);
        }
    } else if (kw("CAPA")) {                    /* CAPA 1 / CAPA 0 / CAPA 3 (limpiar) / CAPA fila,col,glifo */
        int a = (int)expr(), r;
        skip_ws();
        if (*tp == ',') {                       /* tres numeros: poner una celda */
            int f, g;
            tp++;
            f = (int)expr();
            skip_ws();
            if (*tp != ',') { fail("SYNTAX  ERROR"); return; }
            tp++;
            g = (int)expr();
            r = plat_capa(2, a, f, g);
        } else
            r = plat_capa(a, 0, 0, 0);          /* 0 apagar, 1 encender, 3 limpiar */
        if (r < 0) {
            fail("ILLEGAL QUANTITY  ERROR");
            return;
        }
    } else if (kw("PWD")) {
        puts_("~");
        if (cwd[1]) puts_(cwd);
        plat_putc('\n');
    } else if (kw("CLEAR")) {
        plat_clear();
    } else if (kw("MAN")) {
        st_help();
    } else if (kw("UNIX")) {
        st_unix_table();
    } else if (kw("LSBLK") || kw("DF")) {
        st_drives();
    } else if (unix_word()) {
        unix_hint(unix_last, "NO EXISTE EN PC BASIC. ESCRIBE UNIX PARA VER LOS EQUIVALENTES (O BASHTERM PARA BASH)");
        skip_rest();
    } else if (kw("AUDIO")) {
        puts_(plat_audio_info());
        plat_putc('\n');
    } else if (kw("DRIVES")) {
        st_drives();
    } else if (kw("SCRATCH") || kw("DELETE")) {
        st_scratch();
    } else if (kw("MKDIR") || kw("MD")) {
        const char *rest = alias_quote();
        st_mkdir();
        if (rest && !err) tp = rest;
    } else if (kw("RMDIR")) {
        const char *rest = alias_quote();
        if (*tp == '"' && !has_colon(tp)) {     /* RMDIR X: relativa a la carpeta actual */
            if (!get_spec()) return;
            rel_spec(spec);
            if (fs_remove(spec)) fail("?NO SE PUDO BORRAR (TIENE QUE ESTAR VACIA)");
        } else
            st_scratch();
        if (rest && !err) tp = rest;
    } else if (kw("MV") || kw("RENAME")) {
        st_mv_cp(0);
    } else if (kw("CP") || kw("COPY")) {
        st_mv_cp(1);
    } else if (kw("NUCLEOS") || kw("CPUS")) {
        char a[16];
        int n = 0;
        skip_ws();
        while (*tp && *tp != ':' && n < 15)
            a[n++] = *tp++;
        a[n] = 0;
        if (plat_nucleos(a) < 0)
            fail("USE NUCLEOS, NUCLEOS SMP, NUCLEOS AYUDANTES O NUCLEOS UNO");
#ifdef __x86_64__                             /* PERFIL, MEDIR y CACHE: solo 64 bits (el de 32 va al limite) */
    } else if (kw("PYTHON")) {                    /* 0007: PYTHON = Python interactivo; PYTHON "X.PY args" (MicroPython) */
        static const char *const pd[] = { "HD0.1:", "HD0:", "HD1.1:", "HD2.1:", "USB0.1:" };
        char elf[40], prueba[200], nom[96], b1[4];
        unsigned tot;
        int r = -2, k, i, n = 0;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        for (k = 0; k < (int)(sizeof pd / sizeof pd[0]); k++) {     /* el disco donde esta /BIN/PYTHON.ELF */
            for (i = 0; pd[k][i]; i++) elf[i] = pd[k][i];
            { const char *f = "/BIN/PYTHON.ELF"; int j; for (j = 0; f[j]; j++) elf[i + j] = f[j]; elf[i + j] = 0; }
            if (fs_read(elf, b1, 1, &tot) >= 0) break;
        }
        if (k == (int)(sizeof pd / sizeof pd[0])) {
            puts_("NO ENCUENTRO /BIN/PYTHON.ELF (SE HACE CON MAKE PYTHON)\n");
            return;
        }
        /* el programa: tal cual, desde la carpeta actual, o si no esta ahi, en /HOME/BOS (ahi van los ejemplos) */
        while (net_args[n] && net_args[n] != ' ' && n < (int)sizeof nom - 1) { nom[n] = net_args[n]; n++; }
        nom[n] = 0;
        for (i = 0; nom[i] && nom[i] != ':'; i++) ;
        if (n && net_args[0] != '-' && !nom[i]) {            /* sin unidad: se busca */
            int hay = 0, j, p = 0;
            const char *dirs[2] = { cwd, "/HOME/BOS" };
            for (j = 0; j < 2 && !hay; j++) {
                p = 0;
                for (i = 0; pd[k][i]; i++) prueba[p++] = pd[k][i];
                if (nom[0] != '/') {
                    for (i = 0; dirs[j][i] && p < 150; i++) prueba[p++] = dirs[j][i];
                    if (p && prueba[p - 1] != '/') prueba[p++] = '/';
                }
                for (i = 0; nom[i] && p < 198; i++) prueba[p++] = nom[i];
                prueba[p] = 0;
                if (fs_read(prueba, b1, 1, &tot) >= 0) hay = 1;
                if (nom[0] == '/') break;
            }
            if (hay && j == 2) {                    /* encontrado en /HOME/BOS: se le pasa la ruta entera */
                char resto[160];
                int q = 0;
                for (i = n; net_args[i] && q < (int)sizeof resto - 1; i++) resto[q++] = net_args[i];
                resto[q] = 0;
                p = 0;
                { const char *h = "/HOME/BOS/"; for (i = 0; h[i]; i++) net_args[p++] = h[i]; }
                for (i = 0; nom[i] && p < (int)sizeof net_args - 1; i++) net_args[p++] = nom[i];
                for (i = 0; resto[i] && p < (int)sizeof net_args - 1; i++) net_args[p++] = resto[i];
                net_args[p] = 0;
            }
        }
        plat_run3_inline();                     /* como BUSYBOX: la salida queda en esta consola (si no, se borraba) */
        r = plat_run3(elf, net_args);
        if (r < 0)
            exec_fail(r);
    } else if (kw("CACHE")) {              /* CACHE, CACHE VACIAR, CACHE OFF, CACHE ON */
        char ln[128];
        int op = 0;
        skip_ws();
        if (kw("VACIAR")) op = 1;
        else if (kw("OFF")) op = 2;
        else if (kw("ON")) op = 3;
        plat_cache(op, ln);
        puts_(ln);
        plat_putc('\n');
    } else if (kw("ATTR")) {               /* 0008: atributos de un archivo (BOSFS) */
        st_attr(0);
    } else if (kw("FIND")) {
        st_attr(1);
    } else if (kw("CRASH")) {              /* 0008: prueba la pantalla de error */
        int n = -1;
        skip_ws();
        if (*tp >= '0' && *tp <= '9') for (n = 0; *tp >= '0' && *tp <= '9' && n < 100; tp++) n = n * 10 + *tp - '0';
        if (prompt_sig != '#') puts_("?SOLO ROOT\n");
        else if (plat_crash(n) < 0)
            puts_("CRASH N TRUENA EL SISTEMA A PROPOSITO (SE PIERDE LO QUE NO GUARDASTE)\nN: 0 DIVISION, 6 INSTRUCCION, 13 PROTECCION, 14 MEMORIA\n");
    } else if (kw("ZONA")) {               /* 0008: zona horaria */
        char a[16];
        int n = 0;
        skip_ws();
        while (*tp && n < 15)                   /* hasta el final: "ZONA 5:30" lleva dos puntos */
            a[n++] = *tp++;
        while (n && a[n - 1] == ' ') n--;
        a[n] = 0;
        if (plat_zona(a) < 0)
            fail("USE ZONA -6, ZONA 5.5, ZONA UTC O ZONA LOCAL");
    } else if (kw("DISCO")) {              /* DISCO, DISCO AHCI [ESCRIBE], DISCO BIOS */
        char ln[400];
        int op = 0;
        skip_ws();
        if (kw("AHCI")) { skip_ws(); op = kw("ESCRIBE") ? 3 : 1; }
        else if (kw("BIOS")) op = 2;
        plat_disco(op, ln);
        puts_(ln);
        plat_putc('\n');
    } else if (kw("MEDIR")) {               /* MEDIR ["archivo"]: disco, memoria y el propio BASIC */
        char ln[160], arg[100];
        int n = 0;
        unsigned t0, t1;
        skip_ws();
        if (*tp == '"') {
            tp++;
            while (*tp && *tp != '"' && n < 99) arg[n++] = *tp++;
            if (*tp == '"') tp++;
        }
        arg[n] = 0;
        puts_("MIDIENDO...\n");
        plat_medir(0, arg, ln); puts_(ln); plat_putc('\n');
        plat_medir(1, 0, ln); puts_(ln); plat_putc('\n');
        t0 = plat_ms();
        basic_do("FOR Z=1 TO 100000:Y=Z*3-Z/2+Y/7:NEXT");   /* (usa Y y Z) */
        t1 = plat_ms();
        puts_("BASIC: FOR DE 100000 VUELTAS EN ");
        print_int((int)(t1 - t0));
        puts_(" MS\n");
    } else if (kw("PERFIL")) {             /* PERFIL ON empieza a muestrear; PERFIL [n] para y muestra el top */
        char ln[96];
        int i, t = 0;
        skip_ws();
        if (kw("ON")) {
            if (plat_perfil_on() < 0) fail("PERFIL: NO HAY UN BANCO DE RAM LIBRE");
            else puts_("PERFIL: MIDIENDO (PERFIL PARA VER EL RESULTADO)\n");
        } else {
            if (*tp >= '0' && *tp <= '9') t = (int)expr();
            for (i = 0; plat_perfil_line(i, t, ln); i++) {
                puts_(ln);
                plat_putc('\n');
            }
        }
#endif
    } else if (kw("TAREAS") || kw("PS")) {
        char ln[96];
        int i;
        for (i = 0; plat_task_line(i, ln); i++) {
            puts_(ln);
            plat_putc('\n');
        }
    } else if (kw("RAM") || kw("BANCOS")) {
        char ln[96];
        int i;
        for (i = 0; plat_ram_line(i, ln); i++) {
            puts_(ln);
            plat_putc('\n');
            if (plat_break())
                break;
        }
    } else if (kw("PCI") || kw("LSPCI")) {
        char ln[64];
        int i;
        for (i = 0; plat_pci_line(i, ln); i++) {
            puts_(ln);
            plat_putc('\n');
            if (plat_break())
                break;
        }
    } else if (kw("PLOT")) {
        st_plot();
    } else if (kw("LINE")) {
        st_line();
    } else if (kw("BOX")) {
        st_box();
    } else if (kw("CIRCLE")) {
        st_circle();
    } else if (kw("BEEP")) {
        st_beep();
    } else if (kw("SOUND")) {
        st_sound();
    } else if (kw("SNDWAIT")) {
        plat_sndwait();
    } else if (kw("CDTOC")) {
        st_cdtoc();
    } else if (kw("CDPLAY")) {
        st_cdplay();
    } else if (kw("CDSTOP")) {
        plat_cd_stop();
    } else if (kw("CDEJECT")) {
        int r = plat_cd_eject();
        if (r)
            cd_fail(r);
    } else if (kw("CDSTAT")) {
        st_cdstat();
    } else if (kw("RUNBIN")) {
        char file[STR_MAX + 1];
        int r, i;
        if (!get_spec())
            return;
        for (i = 0; spec[i]; i++) file[i] = spec[i];
        file[i] = 0;
        net_args[0] = 0;
        skip_ws();
        if (*tp == ',') {
            tp++;
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_runbin(file);
        if (r < 0)
            exec_fail(r);
    } else if (kw("BCC")) {                     /* BCC "hola.c -o HOLA.BIN -DX": compilador de C (como bos-gcc) */
        ruby_cmd(2);
    } else if (kw("IRB")) {                     /* el paquete RUBY de la tienda: IRB interactivo */
        ruby_cmd(1);
    } else if (kw("RUBY")) {                    /* RUBY "HOLA.RB ARGS": corre un programa .rb con MRUBY */
        ruby_cmd(0);
    } else if (kw("RUN3")) {                    /* RUN3 "HD0.1:/BIN/HOLA.ELF","args": programa de ring 3 con su NPA */
        char file[STR_MAX + 1];
        int r, i;
        if (!get_spec())
            return;
        for (i = 0; spec[i]; i++) file[i] = spec[i];
        file[i] = 0;
        net_args[0] = 0;
        skip_ws();
        if (*tp == ',') {
            tp++;
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_run3(file, net_args);
        if (r < 0)
            exec_fail(r);
    } else if (kw("RING")) {                    /* RING 3 = al BASIC de anillo 3; RING solo = como esta la cosa.
                                                 * Con los dos abiertos se salta con F1 y F2 sin escribir nada. */
        int n = -1;
        skip_ws();
        if (*tp >= '0' && *tp <= '9')
            n = *tp++ - '0';
        {
            int est = plat_ring_state();        /* 0 = anillo 0 solo, 1 = anillo 0 con sesion en pausa, 2 = somos el de anillo 3 */
            if (est == 2) {
                if (n == 0)
                    puts_("PULSA F1 PARA VOLVER AL BASIC DE ANILLO 0 (ESTE SIGUE VIVO).\n");
                else if (n == 3)
                    puts_("YA ESTAS EN EL BASIC DE ANILLO 3.\n");
                else
                    puts_("ESTAS EN EL BASIC DE ANILLO 3.   F1 = ANILLO 0   F2 = VOLVER AQUI\n");
            } else if (n == 3) {
                int r = plat_ring3();
                if (r < 0)
                    exec_fail(r);
            } else if (n == 0) {
                puts_("YA ESTAS EN EL BASIC DE ANILLO 0.\n");
            } else {
                puts_(est ? "HAY UN BASIC DE ANILLO 3 EN PAUSA: F2 PARA VOLVER A EL.\n"
                          : "SOLO EL BASIC DE ANILLO 0. ESCRIBE RING 3 PARA ABRIR EL DE ANILLO 3.\n");
                puts_("F1 = ANILLO 0   F2 = ANILLO 3\n");
            }
        }
    } else if (kw("SUDO")) {                    /* Super Usuario Destinado Orientado: como en Linux (SUDO "pkg install X") */
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_run3("HD0.1:/BIN/SUDO.ELF", net_args);
        if (r < 0)
            exec_fail(r);
    } else if (kw("BUSYBOX") || kw("BB")) {     /* BUSYBOX "ls -l /BIN": el busybox de /BIN, en anillo 3.
                                                 * Sin argumentos saca su propia lista de comandos. */
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        } else if (*tp && *tp != ':') {         /* sin comillas: el resto de la linea tal cual */
            for (i = 0; tp[i] && tp[i] != ':' && i < (int)sizeof net_args - 1; i++)
                net_args[i] = tp[i];
            net_args[i] = 0;
            tp += i;
        }
        /* El teclado del BASIC es estilo C64: sin shift escribe MAYUSCULAS. Los applets y las
         * opciones de busybox son minusculas ("ls -l"), pero los nombres de archivo de BFS son
         * mayusculas ("/BIN"). Asi que se baja cada palabra salvo las que parecen ruta: las que
         * empiezan por '/' o llevan ':' (unidad). Para forzar mayusculas en una palabra que no
         * es ruta, metela entre comillas simples: 'HOLA'. En una URL se bajan el esquema y el servidor
         * (wget http://...), y la ruta queda como se escribio. */
        {
            int j = 0;
            while (net_args[j]) {
                int ini, ruta = 0, lit = 0;
                while (net_args[j] == ' ') j++;
                ini = j;
                if (net_args[j] == '\'') { lit = 1; }
                for (; net_args[j] && net_args[j] != ' '; j++)
                    if (net_args[j] == '/' || net_args[j] == ':') ruta = 1;
                if (lit) {                       /* 'PALABRA': quitar las comillas, dejar el caso */
                    int k = ini, n = j;
                    if (n - 1 > ini && net_args[n - 1] == '\'') n--;
                    for (k = ini; k < n - 1; k++) net_args[k] = net_args[k + 1];
                    for (; k < j; k++) net_args[k] = ' ';
                    continue;
                }
                if (ruta) {
                    /* una URL ("HTTP://EJEMPLO.COM/X") tambien lleva '/' y ':', pero no es ruta de BFS: el esquema y el
                     * servidor no distinguen mayusculas y wget solo acepta "http://", asi que esos se bajan; la ruta
                     * de despues se deja como se escribio (en otro servidor si importa: usa Shift para minusculas) */
                    int k, url = 0;
                    for (k = ini; k + 2 < j; k++)
                        if (net_args[k] == ':' && net_args[k + 1] == '/' && net_args[k + 2] == '/') { url = k + 3; break; }
                    if (url) {
                        for (k = ini; k < j && (k < url || net_args[k] != '/'); k++)
                            if (net_args[k] >= 'A' && net_args[k] <= 'Z') net_args[k] = (char)(net_args[k] + 32);
                    }
                    continue;
                }
                { int k; for (k = ini; k < j; k++)
                    if (net_args[k] >= 'A' && net_args[k] <= 'Z') net_args[k] = (char)(net_args[k] + 32); }
            }
        }
        plat_run3_inline();                 /* su salida va aqui, no a la pantalla de anillo 3 */
        r = plat_run3("HD0.1:/BIN/BUSYBOX.ELF", net_args);
        if (r < 0)
            exec_fail(r);
    } else if (kw("NPA")) {                     /* procesos activos: NPA 1-3 son el sistema, los programas desde el 4 */
        char ln[96];
        int i;
        for (i = 0; npa_line(i, ln); i++) {
            puts_(ln);
            plat_putc('\n');
        }
    } else if (kw("DESKTOP")) {
        char mon[24];
        int r = plat_exec("GUI.SYS");
        while (r >= 0 && plat_desk_monitor(mon)) {     /* CONFIG pidio otra resolucion: aplicarla y volver a abrirlo */
            plat_monitor(mon);
            r = plat_exec("GUI.SYS");
        }
        if (r < 0)
            exec_fail(r);
    } else if (kw("NET")) {
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_exec("NET.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("BN")) {
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_exec("BN.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("BNM")) {
        int r, i, j = 0;
        const char *m = "@bnm ";
        skip_ws();
        while (m[j]) net_args[j] = m[j], j++;
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && j < (int)sizeof net_args - 1; i++)
                net_args[j++] = spec[i];
        }
        net_args[j] = 0;
        r = plat_exec("BN.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("EDITOR")) {
        int r, i = 0;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {                         /* EDITOR "PROGRAMA.C" */
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
        } else {                                  /* EDITOR PROGRAMA.C (sin comillas) */
            while (*tp && i < (int)sizeof net_args - 1)
                net_args[i++] = *tp++;
            while (i > 0 && net_args[i - 1] == ' ')
                i--;
        }
        net_args[i] = 0;
        r = plat_exec("EDITOR.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("PLAY")) {
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp == '"') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_exec("PLAY.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("SAY")) {
        int r, i;
        net_args[0] = 0;
        skip_ws();
        if (*tp && *tp != ':') {
            if (!get_spec())
                return;
            for (i = 0; spec[i] && i < (int)sizeof net_args - 1; i++)
                net_args[i] = spec[i];
            net_args[i] = 0;
        }
        r = plat_exec("SAY.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("PKG")) {
        int r = plat_exec("PKG.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("IA")) {
        int r = plat_exec("IA.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("FORO")) {
        int r = plat_exec("FORO.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("INSTALL")) {
        int r = plat_exec("INSTALL.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("STALL")) {
        int n = expr();
        if (!err) plat_stall(n < 0 ? 0 : n > 60 ? 60 : n);
    } else if (kw("LAG")) {
        plat_lag();
    } else if (kw("MONITOR")) {
        char a[16];
        int n = 0;
        skip_ws();
        while (*tp && *tp != ':' && n < 15)
            a[n++] = *tp++;
        while (*tp && *tp != ':')
            tp++;
        a[n] = 0;
        if (plat_monitor(a) < 0)
            fail("USE MONITOR, MONITOR 1920,1080, MONITOR AUTO O MONITOR BIOS");
    } else if (kw("LETRA") || kw("FONT")) {
        char a[8];
        int n = 0;
        skip_ws();
        while (*tp && *tp != ':' && n < 7)
            a[n++] = *tp++;
        while (*tp && *tp != ':')
            tp++;
        a[n] = 0;
        if (plat_font(a) < 0)
            fail("USE LETRA 1, 2, 3, 4 O LETRA 0 (AUTOMATICA)");
    } else if (kw("KEYB")) {
        char a[8];
        int n = 0;
        skip_ws();
        while (*tp && *tp != ':' && n < 7)
            a[n++] = *tp++;
        while (*tp && *tp != ':')
            tp++;
        a[n] = 0;
        if (plat_keyb(a) < 0)
            fail("USE KEYB, KEYB ES, KEYB LA O KEYB US");
    } else if (kw("TINYCORE")) {
        int r = plat_exec("TINYCORE.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("BASHTERM")) {
        int r = plat_exec("BASHTERM.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("YAAI")) {
        int r = plat_exec("YAAI.APP");
        if (r < 0)
            exec_fail(r);
    } else if (kw("EXEC")) {
        st_exec();
    } else if (kw("LOCATE")) {
        st_locate();
    } else if (kw("SLEEP")) {
        st_sleep();
    } else if (kw("SPRITE")) {
        st_sprite();
    } else if (kw("FRAME")) {
        st_frame();
    } else if (kw("POKE")) {
        st_poke();
    } else if (kw("LIST")) {
        st_list();
    } else if (kw("RUN")) {
        st_run();
    } else if (kw("NEW")) {
        nlines = 0;
        clear_state();
        running = 0;
    } else if (kw("HELP")) {
        st_help();
    } else if (kw("REBOOT")) {
        plat_reboot();
    } else if (is_alpha(*tp)) {
        st_let();
    } else {
        fail("SYNTAX  ERROR");
    }
}

/* ------------------------------------------------------------------ */
/* bucle de ejecucion                                                  */
/* ------------------------------------------------------------------ */

static void report_error(void)
{
    plat_putc('?');
    puts_(err);
    if (pc >= 0 && pc < nlines) {
        puts_(" IN ");
        print_int(prog[pc].num);
    }
    plat_putc('\n');
}

static void run_loop(void)
{
    while (running) {
        if (plat_break()) {
            puts_("BREAK");
            if (pc >= 0 && pc < nlines) {
                puts_(" IN ");
                print_int(prog[pc].num);
            }
            plat_putc('\n');
            running = 0;
            break;
        }

        exec_statement();

        if (!err && running && !jumped) {
            skip_ws();
            if (*tp == ':') {
                tp++;
            } else if (*tp == 0) {
                if (pc < 0) {
                    running = 0;
                } else if (++pc >= nlines) {
                    running = 0;
                } else {
                    tp = prog[pc].text;
                }
            } else {
                err = "SYNTAX  ERROR";
            }
        }
        jumped = 0;

        if (err) {
            report_error();
            running = 0;
        }
    }
}

/* ---- para los programas compilados (kapi 5): una sentencia o expresion suelta, guardando el estado ---- */
struct qstate { const char *tp; int pc, running, jumped; const char *err; };
static void q_save(struct qstate *s) { s->tp = tp; s->pc = pc; s->running = running; s->jumped = jumped; s->err = err; }
static void q_load(const struct qstate *s) { tp = s->tp; pc = s->pc; running = s->running; jumped = s->jumped; err = s->err; }

int basic_do(const char *stmt)
{
    static char qbuf[4][LINE_LEN];             /* una sentencia puede llamar a otra (EXEC dentro de EXEC...) */
    static int qdepth;
    struct qstate s;
    int bad;
    if (qdepth >= 4)
        return -1;
    q_save(&s);
    normalize(qbuf[qdepth], stmt);
    tp = qbuf[qdepth++];
    pc = -1;
    err = 0;
    running = 1;
    jumped = 0;
    run_loop();
    bad = err != 0;
    qdepth--;
    q_load(&s);
    return bad ? -1 : 0;
}

int basic_eval(const char *e, int *val)
{
    static char ebuf[LINE_LEN];
    struct qstate s;
    int v, bad;
    q_save(&s);
    normalize(ebuf, e);
    tp = ebuf;
    err = 0;
    v = expr();
    skip_ws();
    if (!err && *tp)
        err = "SYNTAX  ERROR";
    if (err)
        report_error();
    bad = err != 0;
    q_load(&s);
    if (!bad && val)
        *val = v;
    return bad ? -1 : 0;
}

int basic_bytes_free(void)
{
    return (MAX_LINES - nlines) * LINE_LEN - 1;
}


void basic_banner(void)
{
    print_int(basic_bytes_free());
    puts_(" BASIC BYTES FREE\n\n");
    basic_prompt();
}

void basic_init(void)
{
    nlines = 0;
    clear_state();
    rng ^= plat_seed();
    if (!rng)
        rng = 2463534242u;
}

int basic_exec_line(char *line)
{
    char *p = line;
    char norm[LINE_LEN];

    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == 0)
        return 0;

    if (is_digit(*p)) {                         /* linea de programa */
        int n = 0;
        while (is_digit(*p)) {
            n = n * 10 + (*p - '0');
            p++;
            if (n > 65535)
                break;
        }
        if (n < 1 || n > 65535) {
            puts_("?ILLEGAL QUANTITY  ERROR\n");
            return 0;
        }
        while (*p == ' ' || *p == '\t')
            p++;
        normalize(norm, p);
        store_line(n, norm);
        return 0;
    }

    normalize(imm, p);                          /* modo directo */
    pc = -1;
    tp = imm;
    err = 0;
    running = 1;
    jumped = 0;
    run_loop();
    return 1;
}
