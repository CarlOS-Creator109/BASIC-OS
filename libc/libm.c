/* libm.c - math.h de la libc de BASIC-OS. Se compila CON SSE (ver Makefile). Precision de double razonable para
 * layout y graficos; no pretende ser una libm certificada. */
#include <math.h>
#include <time.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>

double fabs(double x) { return __builtin_fabs(x); }
float  fabsf(float x) { return __builtin_fabsf(x); }
double sqrt(double x) { double r; __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x)); return r; }
float  sqrtf(float x) { float r; __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x)); return r; }

double trunc(double x)
{
    if (!(fabs(x) < 4503599627370496.0)) return x;      /* ya es entero, infinito o NaN */
    return (double)(long long)x;
}
double floor(double x) { double t = trunc(x); return t > x ? t - 1.0 : t; }
double ceil(double x)  { double t = trunc(x); return t < x ? t + 1.0 : t; }
double round(double x) { return x < 0 ? -floor(-x + 0.5) : floor(x + 0.5); }
long   lround(double x) { return (long)round(x); }
float  truncf(float x) { return (float)trunc(x); }
float  floorf(float x) { return (float)floor(x); }
float  ceilf(float x)  { return (float)ceil(x); }
float  roundf(float x) { return (float)round(x); }
long   lroundf(float x) { return (long)round(x); }
double fmod(double x, double y) { if (y == 0) return NAN; return x - trunc(x / y) * y; }
float  fmodf(float x, float y) { return (float)fmod(x, y); }
double fmin(double a, double b) { return a < b ? a : b; }
double fmax(double a, double b) { return a > b ? a : b; }
float  fminf(float a, float b) { return a < b ? a : b; }
float  fmaxf(float a, float b) { return a > b ? a : b; }
double modf(double x, double *ip) { double t = trunc(x); *ip = t; return x - t; }
double hypot(double x, double y) { return sqrt(x * x + y * y); }

double ldexp(double x, int e)
{
    while (e > 0) { x *= 2.0; e--; }
    while (e < 0) { x *= 0.5; e++; }
    return x;
}

double frexp(double x, int *e)
{
    *e = 0;
    if (x == 0 || isnan(x) || isinf(x)) return x;
    while (fabs(x) >= 1.0) { x *= 0.5; (*e)++; }
    while (fabs(x) < 0.5) { x *= 2.0; (*e)--; }
    return x;
}

/* exp y log por reduccion de rango + series */
double exp(double x)
{
    int k;
    double r, term, sum;
    int i;
    if (x > 709) return HUGE_VAL;
    if (x < -745) return 0;
    k = (int)round(x / M_LN2);
    r = x - k * M_LN2;
    sum = 1; term = 1;
    for (i = 1; i < 25; i++) { term *= r / i; sum += term; }
    return ldexp(sum, k);
}

double log(double x)
{
    int e;
    double m, y, y2, sum, term;
    int i;
    if (x < 0 || isnan(x)) return NAN;
    if (x == 0) return -HUGE_VAL;
    if (isinf(x)) return x;
    m = frexp(x, &e);                       /* x = m * 2^e, m en [0.5, 1) */
    m *= 2; e--;                            /* m en [1, 2) */
    y = (m - 1) / (m + 1);
    y2 = y * y; sum = 0; term = y;
    for (i = 1; i < 60; i += 2) { sum += term / i; term *= y2; }
    return 2 * sum + e * M_LN2;
}

double log10(double x) { return log(x) / 2.302585092994045684; }
double log2(double x)  { return log(x) / M_LN2; }
float  expf(float x) { return (float)exp(x); }
float  logf(float x) { return (float)log(x); }

double pow(double x, double y)
{
    double iy;
    if (y == 0) return 1;
    if (x == 0) return y > 0 ? 0 : HUGE_VAL;
    if (modf(y, &iy) == 0 && fabs(y) < 1e9) {        /* exponente entero: multiplicaciones exactas */
        long long n = (long long)iy;
        double r = 1, b = x;
        int neg = n < 0;
        if (neg) n = -n;
        while (n) { if (n & 1) r *= b; b *= b; n >>= 1; }
        return neg ? 1 / r : r;
    }
    if (x < 0) return NAN;
    return exp(y * log(x));
}
float powf(float x, float y) { return (float)pow(x, y); }

/* trigonometria: reduccion a [-pi/4, pi/4] y series de Taylor */
static double sin_k(double x) { double x2 = x * x; return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72 * (1 - x2 / 110 * (1 - x2 / 156)))))); }
static double cos_k(double x) { double x2 = x * x; return 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56 * (1 - x2 / 90 * (1 - x2 / 132))))); }

static int reduce(double x, double *r)
{
    double q = round(x / M_PI_2);
    *r = x - q * M_PI_2;
    return (int)((long long)q & 3);
}

double sin(double x)
{
    double r;
    if (isnan(x) || isinf(x)) return NAN;
    switch (reduce(x, &r)) {
    case 0: return sin_k(r);
    case 1: return cos_k(r);
    case 2: return -sin_k(r);
    default: return -cos_k(r);
    }
}

double cos(double x)
{
    double r;
    if (isnan(x) || isinf(x)) return NAN;
    switch (reduce(x, &r)) {
    case 0: return cos_k(r);
    case 1: return -sin_k(r);
    case 2: return -cos_k(r);
    default: return sin_k(r);
    }
}

double tan(double x) { return sin(x) / cos(x); }

double atan(double x)
{
    int inv = 0, neg = x < 0, red = 0;
    double sum, term, x2;
    int i;
    if (neg) x = -x;
    if (x > 1) { x = 1 / x; inv = 1; }
    if (x > 0.26794919243) { x = (x * 1.7320508075688772 - 1) / (x + 1.7320508075688772); red = 1; }  /* atan(x) = pi/6 + atan(...) */
    x2 = x * x; sum = 0; term = x;
    for (i = 1; i < 40; i += 2) { sum += term / i; term *= -x2; }
    if (red) sum += M_PI / 6;
    if (inv) sum = M_PI_2 - sum;
    return neg ? -sum : sum;
}

double atan2(double y, double x)
{
    if (x > 0) return atan(y / x);
    if (x < 0) return y >= 0 ? atan(y / x) + M_PI : atan(y / x) - M_PI;
    return y > 0 ? M_PI_2 : y < 0 ? -M_PI_2 : 0;
}

double asin(double x) { if (x < -1 || x > 1) return NAN; return atan2(x, sqrt(1 - x * x)); }
double acos(double x) { if (x < -1 || x > 1) return NAN; return atan2(sqrt(1 - x * x), x); }

/* strtod / strtof / atof viven aqui porque necesitan coma flotante */
double strtod(const char *s, char **end)
{
    const char *p = s;
    double v = 0, scale = 1;
    int neg = 0, any = 0, e = 0, eneg = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    while (isdigit((unsigned char)*p)) { v = v * 10 + (*p++ - '0'); any = 1; }
    if (*p == '.') {
        p++;
        while (isdigit((unsigned char)*p)) { scale *= 0.1; v += (*p++ - '0') * scale; any = 1; }
    }
    if (!any) { if (end) *end = (char *)s; return 0; }
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        if (*q == '+' || *q == '-') eneg = *q++ == '-';
        if (isdigit((unsigned char)*q)) {
            while (isdigit((unsigned char)*q)) e = e * 10 + (*q++ - '0');
            p = q;
            v *= pow(10, eneg ? -e : e);
        }
    }
    if (end) *end = (char *)p;
    return neg ? -v : v;
}
float strtof(const char *s, char **end) { return (float)strtod(s, end); }
double atof(const char *s) { return strtod(s, 0); }

/* ---- %f %e %g para printf (lo llama libc.c; aqui si se puede leer un double) ---- */
static int put_digits(char *o, double ip)          /* parte entera (>= 0, ya entera) en decimal */
{
    char t[320];
    int n = 0, i;
    do { double q = floor(ip / 10); int d = (int)(ip - q * 10); if (d < 0) d = 0; if (d > 9) d = 9; t[n++] = (char)('0' + d); ip = q; }
    while (ip >= 1 && n < 310);
    for (i = 0; i < n; i++) o[i] = t[n - 1 - i];
    return n;
}

static int fmt_fixed(char *o, double v, int prec, int alt)
{
    double scale = pow(10, prec), ip, fr;
    int n, i;
    {   double x = v * scale, f = floor(x), d = x - f;   /* redondeo a 'prec' decimales; los medios exactos, al par */
        if (d > 0.5 || (d == 0.5 && fmod(f, 2) != 0)) f += 1;
        v = f; }
    ip = floor(v / scale);
    fr = v - ip * scale;
    n = put_digits(o, ip);
    if (prec > 0 || alt) o[n++] = '.';
    for (i = prec - 1; i >= 0; i--) {              /* decimales, con ceros a la izquierda */
        double q = floor(fr / 10);
        o[n + i] = (char)('0' + (int)(fr - q * 10));
        fr = q;
    }
    return n + prec;
}

static int fmt_exp(char *o, double v, int prec, int alt, int upper)
{
    int e = 0, n;
    if (v != 0) {
        while (v >= 10) { v /= 10; e++; }
        while (v < 1) { v *= 10; e--; }
        {   double x = v * pow(10, prec), f = floor(x), d = x - f;
            if (d > 0.5 || (d == 0.5 && fmod(f, 2) != 0)) f += 1;
            if (f >= 10 * pow(10, prec)) { v /= 10; e++; } }
    }
    n = fmt_fixed(o, v, prec, alt);
    o[n++] = upper ? 'E' : 'e';
    o[n++] = e < 0 ? '-' : '+';
    if (e < 0) e = -e;
    if (e >= 100) o[n++] = (char)('0' + e / 100);
    o[n++] = (char)('0' + e / 10 % 10);
    o[n++] = (char)('0' + e % 10);
    return n;
}

int libc_fmt_double(char *out, size_t cap, va_list ap, int conv, int prec, int plus, int space, int alt)
{
    double v = va_arg(ap, double);
    char b[352];
    int n = 0, upper = conv == 'F' || conv == 'E' || conv == 'G';
    if (signbit(v)) { b[n++] = '-'; v = -v; }
    else if (plus) b[n++] = '+';
    else if (space) b[n++] = ' ';
    if (prec < 0) prec = 6;
    if (prec > 40) prec = 40;
    if (isnan(v) || isinf(v)) {
        const char *t = isnan(v) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        while (*t) b[n++] = *t++;
    } else if (conv == 'f' || conv == 'F') {
        if (v >= 1e300) { b[n++] = '?'; }          /* fuera de lo razonable */
        else n += fmt_fixed(b + n, v, prec, alt);
    } else if (conv == 'e' || conv == 'E') {
        n += fmt_exp(b + n, v, prec, alt, upper);
    } else {                                       /* %g: el mas corto, sin ceros de sobra */
        int e = 0, start = n, p = prec ? prec : 1;
        double t = v;
        if (t != 0) {
            double x, f, d;
            while (t >= 10) { t /= 10; e++; }
            while (t < 1) { t *= 10; e--; }
            x = t * pow(10, p - 1); f = floor(x); d = x - f;     /* si al redondear sube un digito, sube el exponente */
            if (d > 0.5 || (d == 0.5 && fmod(f, 2) != 0)) f += 1;
            if (f >= pow(10, p)) e++;
        }
        if (e < -4 || e >= p) n += fmt_exp(b + n, v, p - 1, alt, upper);
        else n += fmt_fixed(b + n, v, p - 1 - e, alt);
        if (!alt) {                                /* quitar ceros finales de la parte decimal */
            int i, dot = -1, ex = n;
            for (i = start; i < n; i++) { if (b[i] == '.') dot = i; if (b[i] == 'e' || b[i] == 'E') { ex = i; break; } }
            if (dot >= 0) {
                int z = ex;
                while (z > dot + 1 && b[z - 1] == '0') z--;
                if (z == dot + 1) z = dot;
                memmove(b + z, b + ex, (size_t)(n - ex));
                n -= ex - z;
            }
        }
    }
    if ((size_t)n >= cap) n = (int)cap - 1;
    memcpy(out, b, (size_t)n);
    out[n] = 0;
    return n;
}

/* raiz cubica: pow no acepta base negativa, asi que se saca el signo; un paso de Newton afina el ultimo bit */
double cbrt(double x)
{
    double r, a = x < 0 ? -x : x;
    if (a == 0 || a != a || a > 1.7e308) return x;
    r = pow(a, 1.0 / 3.0);
    r = r - (r * r * r - a) / (3.0 * r * r);
    return x < 0 ? -r : r;
}
float cbrtf(float x) { return (float)cbrt(x); }
double difftime(time_t a, time_t b) { return (double)(a - b); }
