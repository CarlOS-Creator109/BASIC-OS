/* c64sid.c - el SID (MOS 6581/8580) del emulador de C64. Solo enteros: BOS compila los modulos sin coma flotante.
 *
 * Cada cuadro, c64.c anota las escrituras al SID con su ciclo (c->slog). c64_sid_render() reparte los ciclos del
 * cuadro entre las muestras pedidas y aplica cada escritura en la muestra que le toca, asi una nota que empieza a
 * mitad de cuadro suena a mitad de cuadro.
 *
 * Por voz: acumulador de 24 bits, ondas triangulo / sierra / pulso / ruido (LFSR de 23 bits) y sus combinaciones
 * (como AND, que es lo que mas se parece), sync y ring con la voz anterior, bit de TEST, y el ADSR como el chip: los
 * periodos de la tabla del 6581 y la curva "exponencial" del decaimiento y la relajacion. Filtro de estado variable
 * (pasa-bajos, banda y altos, 12 dB) con resonancia; voz 3 apagable; volumen de 4 bits. */
#include "c64.h"

/* ciclos por paso del ADSR para cada valor de 4 bits (los del 6581) */
static const unsigned adsr_per[16] = { 9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251 };

static int exp_per(int env)
{
    if (env >= 0x5D) return 1;
    if (env >= 0x36) return 2;
    if (env >= 0x1A) return 4;
    if (env >= 0x0E) return 8;
    if (env >= 0x06) return 16;
    if (env > 0) return 30;
    return 1;
}

/* una escritura llega al sintetizador */
static void sid_aplicar(struct c64 *c, int reg, int val)
{
    c->sreg[reg & 31] = (c64u8)val;
    if (reg < 21 && reg % 7 == 4) {                     /* registro de control: gate y test */
        struct c64sid_voz *v = &c->sv[reg / 7];
        int g = val & 1;
        if (g && !v->gate) { v->estado = 0; }           /* sube el gate: ataque */
        if (!g && v->gate) { v->estado = 2; }           /* baja: relajacion */
        v->gate = g;
        if (val & 8) { v->acc = 0; v->lfsr = 0x7FFFF8; } /* TEST */
    }
}

/* c64.c llama a esto en cada escritura; el ciclo es dentro del cuadro */
static void sid_anotar(struct c64 *c, int reg, int val)
{
    unsigned cyc = (unsigned)(c->cycles - c->frame_cyc0);
    if (c->slog_n < (int)(sizeof c->slog / sizeof c->slog[0])) {
        c->slog[c->slog_n].cyc = cyc;
        c->slog[c->slog_n].reg = (c64u8)reg;
        c->slog[c->slog_n].val = (c64u8)val;
        c->slog_n++;
    } else {
        sid_aplicar(c, reg, val);                       /* cola llena: aplicarla ya (sin tiempo exacto) */
    }
}

/* al empezar un cuadro: si nadie pidio el sonido del anterior, sus escrituras se aplican igual */
static void sid_nuevo_cuadro(struct c64 *c)
{
    int i;
    for (i = 0; i < c->slog_n; i++) sid_aplicar(c, c->slog[i].reg, c->slog[i].val);
    c->slog_n = 0;
    c->frame_cyc0 = c->cycles;
}

static void sid_reset(struct c64 *c)
{
    int i;
    for (i = 0; i < 3; i++) {
        c->sv[i].acc = 0; c->sv[i].lfsr = 0x7FFFF8; c->sv[i].env = 0; c->sv[i].estado = 2;
        c->sv[i].cnt = 0; c->sv[i].expcnt = 0; c->sv[i].gate = 0; c->sv[i].msb_sube = 0;
    }
    for (i = 0; i < 32; i++) c->sreg[i] = 0;
    c->sf_lp = c->sf_bp = 0;
    c->slog_n = 0;
    c->frame_cyc0 = c->cycles;
}

/* el ADSR avanza 'cyc' ciclos */
static void adsr(struct c64 *c, struct c64sid_voz *v, int i, unsigned cyc)
{
    const c64u8 *r = c->sreg + i * 7;
    unsigned per;
    for (;;) {
        int sus = (r[6] >> 4) * 0x11;
        per = v->estado == 0 ? adsr_per[r[5] >> 4] : v->estado == 1 ? adsr_per[r[5] & 15] : adsr_per[r[6] & 15];
        if ((unsigned)v->cnt + cyc < per) { v->cnt += (int)cyc; return; }
        cyc -= per - (unsigned)v->cnt;
        v->cnt = 0;
        if (v->estado == 0) {
            if (++v->env >= 0xFF) { v->env = 0xFF; v->estado = 1; }
        } else if (++v->expcnt >= exp_per(v->env)) {
            v->expcnt = 0;
            if (v->estado == 1) { if (v->env > sus) v->env--; }
            else if (v->env > 0) v->env--;
        }
    }
}

static int ruido(unsigned l)
{
    return (int)(((l >> 22) & 1) << 11 | ((l >> 20) & 1) << 10 | ((l >> 16) & 1) << 9 | ((l >> 13) & 1) << 8 |
                 ((l >> 11) & 1) << 7 | ((l >> 7) & 1) << 6 | ((l >> 4) & 1) << 5 | ((l >> 2) & 1) << 4);
}

void c64_sid_render(struct c64 *c, short *out, int n)
{
    unsigned long long cps;             /* ciclos por muestra, 16.16 */
    unsigned long long cfrac = 0;
    int k, w = 0;
    if (n <= 0) return;
    cps = ((unsigned long long)C64_FRAME_CYC << 16) / (unsigned)n;
    for (k = 0; k < n; k++) {
        unsigned cyc, i;
        int salida[3], filt = 0, directo = 0, mix;
        unsigned msb_antes[3];
        unsigned long long hasta = ((unsigned long long)(k + 1) * C64_FRAME_CYC) / (unsigned)n;
        /* escrituras que caen antes del fin de esta muestra */
        while (w < c->slog_n && c->slog[w].cyc < hasta) { sid_aplicar(c, c->slog[w].reg, c->slog[w].val); w++; }
        cfrac += cps;
        cyc = (unsigned)(cfrac >> 16);
        cfrac &= 0xFFFF;
        for (i = 0; i < 3; i++) msb_antes[i] = (unsigned)(c->sv[i].acc >> 39) & 1;
        /* osciladores */
        for (i = 0; i < 3; i++) {
            struct c64sid_voz *v = &c->sv[i];
            const c64u8 *r = c->sreg + i * 7;
            unsigned fn = r[0] | (unsigned)r[1] << 8;
            if (r[4] & 8) { v->acc = 0; continue; }
            {
                unsigned long long viejo = v->acc >> 16, nuevo;
                unsigned long long suma = v->acc + (unsigned long long)fn * cps;
                int flancos;
                nuevo = suma >> 16;
                flancos = (int)(((nuevo + 0x80000) >> 20) - ((viejo + 0x80000) >> 20));   /* bit 19 sube: reloj del ruido */
                while (flancos-- > 0) {
                    unsigned b = ((v->lfsr >> 22) ^ (v->lfsr >> 17)) & 1;
                    v->lfsr = ((v->lfsr << 1) | b) & 0x7FFFFF;
                }
                v->acc = suma & ((1ULL << 40) - 1);
            }
        }
        for (i = 0; i < 3; i++) {
            unsigned msb = (unsigned)(c->sv[i].acc >> 39) & 1;
            c->sv[i].msb_sube = !msb_antes[i] && msb;
        }
        /* sync: la voz se reinicia cuando la anterior (0 <- 2, 1 <- 0, 2 <- 1) pasa por cero */
        for (i = 0; i < 3; i++) {
            unsigned src = (i + 2) % 3;
            if ((c->sreg[i * 7 + 4] & 2) && c->sv[src].msb_sube) c->sv[i].acc = 0;
        }
        /* ondas */
        for (i = 0; i < 3; i++) {
            struct c64sid_voz *v = &c->sv[i];
            const c64u8 *r = c->sreg + i * 7;
            unsigned a = (unsigned)(v->acc >> 16) & 0xFFFFFF, src = (i + 2) % 3;
            int onda = r[4] >> 4, o = 0xFFF, alguna = 0;
            adsr(c, v, (int)i, cyc);
            if (onda & 1) {                             /* triangulo (ring: el MSB lo pone la otra voz) */
                unsigned m = (a >> 23) ^ ((r[4] & 4) ? (unsigned)(c->sv[src].acc >> 39) & 1 : 0);
                o &= (int)(((m ? ~a : a) >> 11) & 0xFFF); alguna = 1;
            }
            if (onda & 2) { o &= (int)(a >> 12); alguna = 1; }
            if (onda & 4) {
                unsigned pw = (r[2] | (unsigned)(r[3] & 15) << 8);
                o &= ((a >> 12) >= pw || (r[4] & 8)) ? 0xFFF : 0; alguna = 1;
            }
            if (onda & 8) { o &= ruido(v->lfsr); alguna = 1; }
            if (!alguna) o = 0x800;                     /* sin onda: silencio (el centro) */
            salida[i] = (o - 0x800) * v->env;           /* +-522000 */
        }
        /* filtro y mezcla */
        {
            int modo = c->sreg[24], res = c->sreg[23] >> 4, rut = c->sreg[23] & 7, fc, f, q;
            for (i = 0; i < 3; i++) {
                if (rut & (1 << i)) filt += salida[i];
                else if (i != 2 || !(modo & 0x80)) directo += salida[i];
            }
            fc = 30 + (int)(((c->sreg[21] & 7) | (unsigned)c->sreg[22] << 3) * 58 / 10);    /* Hz, como el 8580 */
            /* f = 2*pi*fc/fs en Q12 (fs = n * 50); hasta ~0.9 para que no se vuelva inestable */
            f = (int)(25736LL * fc / ((long long)n * 50));
            if (f > 3700) f = 3700;
            q = 5792 - res * 340;                       /* amortiguamiento: 1.41 sin resonancia, ~0.17 con 15 */
            {
                long long hp = (long long)filt - c->sf_lp - (((long long)q * c->sf_bp) >> 12);
                c->sf_bp += (int)((f * hp) >> 12);
                c->sf_lp += (int)(((long long)f * c->sf_bp) >> 12);
                if (c->sf_bp > 4000000) c->sf_bp = 4000000;
                if (c->sf_bp < -4000000) c->sf_bp = -4000000;
                if (c->sf_lp > 4000000) c->sf_lp = 4000000;
                if (c->sf_lp < -4000000) c->sf_lp = -4000000;
                filt = 0;
                if (modo & 0x10) filt += c->sf_lp;
                if (modo & 0x20) filt += c->sf_bp;
                if (modo & 0x40) filt += (int)hp;
            }
            mix = (int)((((long long)directo + filt) * (modo & 15)) >> 10);
            if (mix > 32767) mix = 32767;
            if (mix < -32768) mix = -32768;
            out[k] = (short)mix;
        }
    }
    while (w < c->slog_n) { sid_aplicar(c, c->slog[w].reg, c->slog[w].val); w++; }
    c->slog_n = 0;
}

/* lectura de $D41B / $D41C: la onda y el envolvente de la voz 3 */
static int sid_leer(struct c64 *c, int r)
{
    if (r == 0x1B) {
        unsigned a = (unsigned)(c->sv[2].acc >> 16) & 0xFFFFFF;
        int onda = c->sreg[18] >> 4;
        if (onda & 8) {                                 /* ruido: que cambie en cada lectura (los juegos lo usan de azar) */
            unsigned b = ((c->sv[2].lfsr >> 22) ^ (c->sv[2].lfsr >> 17)) & 1;
            c->sv[2].lfsr = ((c->sv[2].lfsr << 1) | b) & 0x7FFFFF;
            return ruido(c->sv[2].lfsr) >> 4;
        }
        if (onda & 2) return (int)(a >> 16);
        if (onda & 1) return (int)((((a >> 23) ? ~a : a) >> 15) & 0xFF);
        if (onda & 4) return ((a >> 12) >= (c->sreg[16] | (unsigned)(c->sreg[17] & 15) << 8)) ? 0xFF : 0;
        return 0;
    }
    if (r == 0x1C) return c->sv[2].env;
    return 0;
}
