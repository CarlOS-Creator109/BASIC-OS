/* c64.c - nucleo del emulador de C64 (ver c64.h). Sin libc: corre igual en Linux y en BOS. */
#include "c64.h"
#include "c64sid.c"

#define FC 0x01
#define FZ 0x02
#define FI 0x04
#define FD 0x08
#define FB 0x10
#define FU 0x20
#define FV 0x40
#define FN 0x80

static void mset(void *d, int v, unsigned n) { c64u8 *p = d; while (n--) *p++ = (c64u8)v; }

/* =========================== memoria =========================== */
static int cfg(const struct c64 *c) { return (c->port_dat | (c64u8)~c->port_ddr) & 7; }

static c64u8 vic_read(struct c64 *c, int r);
static void vic_write(struct c64 *c, int r, int v);
static c64u8 cia_read(struct c64 *c, struct c64cia *t, int r, int n);
static void cia_write(struct c64 *c, struct c64cia *t, int r, int v);

static c64u8 io_read(struct c64 *c, int a)
{
    if (a < 0xD400) return vic_read(c, a & 63);
    if (a < 0xD800) {                               /* SID: casi todo es solo de escritura */
        int r = a & 31;
        if (r == 0x19 || r == 0x1A) return 0xFF;    /* paletas */
        return (c64u8)sid_leer(c, r);
    }
    if (a < 0xDC00) return (c64u8)(c->color[a & 0x3FF] | 0xF0);
    if (a < 0xDD00) return cia_read(c, &c->cia1, a & 15, 1);
    if (a < 0xDE00) return cia_read(c, &c->cia2, a & 15, 2);
    return 0xFF;
}

static void io_write(struct c64 *c, int a, int v)
{
    if (a < 0xD400) { vic_write(c, a & 63, v); return; }
    if (a < 0xD800) {
        c->sid[a & 31] = (c64u8)v;
        sid_anotar(c, a & 31, v);
        return;
    }
    if (a < 0xDC00) { c->color[a & 0x3FF] = (c64u8)(v & 15); return; }
    if (a < 0xDD00) { cia_write(c, &c->cia1, a & 15, v); return; }
    if (a < 0xDE00) { cia_write(c, &c->cia2, a & 15, v); return; }
}

static c64u8 rd(struct c64 *c, int a)
{
    int k;
    a &= 0xFFFF;
    if (a < 2) {
        if (a == 0) return c->port_ddr;
        return (c64u8)((c->port_dat & c->port_ddr) | (~c->port_ddr & 0x17));
    }
    if (a < 0xA000) return c->ram[a];
    k = cfg(c);
    if (a < 0xC000) return (k & 3) == 3 ? c->basic[a - 0xA000] : c->ram[a];
    if (a < 0xD000) return c->ram[a];
    if (a < 0xE000) {
        if (!(k & 3)) return c->ram[a];
        return (k & 4) ? io_read(c, a) : c->chargen[a - 0xD000];
    }
    return (k & 2) ? c->kernal[a - 0xE000] : c->ram[a];
}

static void wr(struct c64 *c, int a, int v)
{
    int k;
    a &= 0xFFFF;
    v &= 0xFF;
    if (a < 2) {
        if (a == 0) c->port_ddr = (c64u8)v; else c->port_dat = (c64u8)v;
        c->ram[a] = (c64u8)v;
        return;
    }
    if (a >= 0xD000 && a < 0xE000) {
        k = cfg(c);
        if ((k & 3) && (k & 4)) { io_write(c, a, v); return; }
    }
    c->ram[a] = (c64u8)v;
}

c64u8 c64_peek(struct c64 *c, int a) { return rd(c, a); }
void c64_poke(struct c64 *c, int a, int v) { wr(c, a, v); }

/* lo que ve el VIC: su banco de 16 KB (CIA2 PA0-1), con la ROM de caracteres en $1000-$1FFF de los bancos 0 y 2 */
static c64u8 vread(const struct c64 *c, int a)
{
    int bank = 3 - ((c->cia2.pra | (c64u8)~c->cia2.ddra) & 3);
    a &= 0x3FFF;
    if ((bank == 0 || bank == 2) && a >= 0x1000 && a < 0x2000)
        return c->chargen[a - 0x1000];
    return c->ram[bank * 0x4000 + a];
}

/* =========================== CIA =========================== */
static void cia_irq_set(struct c64cia *t, int bit) { t->icr_data |= (c64u8)bit; }

static c64u8 cia_read(struct c64 *c, struct c64cia *t, int r, int n)
{
    int i, j, v;
    switch (r) {
    case 0:
        v = t->pra | (c64u8)~t->ddra;
        if (n == 1) {                                   /* teclado al reves (PB manda) y joystick 2 */
            int pb = t->prb | (c64u8)~t->ddrb;
            for (i = 0; i < 8; i++)
                for (j = 0; j < 8; j++)
                    if ((c->keymat[i] & (1 << j)) && !(pb & (1 << j)))
                        v &= ~(1 << i);
            v &= ~(c->joy2 & 0x1F);
        }
        return (c64u8)v;
    case 1:
        v = t->prb | (c64u8)~t->ddrb;
        if (n == 1) {
            int pa = t->pra | (c64u8)~t->ddra;
            for (i = 0; i < 8; i++)
                if (!(pa & (1 << i)))
                    v &= ~c->keymat[i];
            v &= ~(c->joy1 & 0x1F);
        }
        return (c64u8)v;
    case 2: return t->ddra;
    case 3: return t->ddrb;
    case 4: return (c64u8)t->ta;
    case 5: return (c64u8)(t->ta >> 8);
    case 6: return (c64u8)t->tb;
    case 7: return (c64u8)(t->tb >> 8);
    case 8: case 9: case 10: case 11: {
        int k = r - 8;
        if (r == 11 && !t->tod_latched) {               /* leer las horas congela la hora hasta leer las decimas */
            for (i = 0; i < 4; i++) t->tod_latch[i] = t->tod[i];
            t->tod_latched = 1;
        }
        v = t->tod_latched ? t->tod_latch[k] : t->tod[k];
        if (r == 8) t->tod_latched = 0;
        return (c64u8)v;
    }
    case 12: return t->sdr;
    case 13:
        v = t->icr_data | ((t->icr_data & t->icr_mask & 0x1F) ? 0x80 : 0);
        t->icr_data = 0;
        return (c64u8)v;
    case 14: return (c64u8)(t->cra & ~0x10);
    case 15: return (c64u8)(t->crb & ~0x10);
    }
    return 0xFF;
}

static void cia_write(struct c64 *c, struct c64cia *t, int r, int v)
{
    (void)c;
    switch (r) {
    case 0: t->pra = (c64u8)v; break;
    case 1: t->prb = (c64u8)v; break;
    case 2: t->ddra = (c64u8)v; break;
    case 3: t->ddrb = (c64u8)v; break;
    case 4: t->la = (c64u16)((t->la & 0xFF00) | v); break;
    case 5: t->la = (c64u16)((t->la & 0xFF) | (v << 8)); if (!(t->cra & 1)) t->ta = t->la; break;
    case 6: t->lb = (c64u16)((t->lb & 0xFF00) | v); break;
    case 7: t->lb = (c64u16)((t->lb & 0xFF) | (v << 8)); if (!(t->crb & 1)) t->tb = t->lb; break;
    case 8: case 9: case 10: case 11: {
        c64u8 *d = (t->crb & 0x80) ? t->tod_alarm : t->tod;
        d[r - 8] = (c64u8)v;
        if (!(t->crb & 0x80)) {
            if (r == 11) t->tod_stopped = 1;
            if (r == 8) t->tod_stopped = 0;
        }
        break;
    }
    case 12: t->sdr = (c64u8)v; break;
    case 13:
        if (v & 0x80) t->icr_mask |= (c64u8)(v & 0x1F);
        else t->icr_mask &= (c64u8)~(v & 0x1F);
        break;
    case 14:
        t->cra = (c64u8)v;
        if (v & 0x10) { t->ta = t->la; t->cra &= ~0x10; }
        break;
    case 15:
        t->crb = (c64u8)v;
        if (v & 0x10) { t->tb = t->lb; t->crb &= ~0x10; }
        break;
    }
}

/* cuenta n ciclos */
static void cia_tick(struct c64cia *t, int n)
{
    int unders = 0;
    if ((t->cra & 1) && !(t->cra & 0x20)) {
        int left = n;
        while (left > 0) {
            if (left <= t->ta) { t->ta = (c64u16)(t->ta - left); break; }
            left -= t->ta + 1;
            unders++;
            cia_irq_set(t, 1);
            t->ta = t->la ? t->la : 1;
            if (t->cra & 0x08) { t->cra &= ~1; break; }     /* un solo disparo */
        }
    }
    if (t->crb & 1) {
        int mode = (t->crb >> 5) & 3, cnt = mode == 0 ? n : (mode == 2 ? unders : 0);
        while (cnt > 0) {
            if (cnt <= t->tb) { t->tb = (c64u16)(t->tb - cnt); break; }
            cnt -= t->tb + 1;
            cia_irq_set(t, 2);
            t->tb = t->lb ? t->lb : 1;
            if (t->crb & 0x08) { t->crb &= ~1; break; }
        }
    }
}

static c64u8 bcd_inc(c64u8 v) { v++; if ((v & 15) > 9) v = (c64u8)((v & 0xF0) + 0x10); return v; }

/* TOD: un cuadro = 1/50 s */
static void cia_tod(struct c64cia *t)
{
    if (t->tod_stopped || ++t->tod_div < 5)
        return;
    t->tod_div = 0;
    t->tod[0] = bcd_inc(t->tod[0]);
    if (t->tod[0] > 9) {
        t->tod[0] = 0;
        t->tod[1] = bcd_inc(t->tod[1]);
        if (t->tod[1] >= 0x60) {
            t->tod[1] = 0;
            t->tod[2] = bcd_inc(t->tod[2]);
            if (t->tod[2] >= 0x60) {
                int pm = t->tod[3] & 0x80, h = t->tod[3] & 0x1F;
                t->tod[2] = 0;
                h = bcd_inc((c64u8)h);
                if (h == 0x12) pm ^= 0x80;
                if (h == 0x13) h = 1;
                t->tod[3] = (c64u8)(h | pm);
            }
        }
    }
    if (t->tod[0] == t->tod_alarm[0] && t->tod[1] == t->tod_alarm[1] && t->tod[2] == t->tod_alarm[2] &&
        t->tod[3] == t->tod_alarm[3])
        cia_irq_set(t, 4);
}

/* =========================== VIC-II =========================== */
static c64u8 vic_read(struct c64 *c, int r)
{
    c64u8 v;
    switch (r) {
    case 0x11: return (c64u8)((c->vic[0x11] & 0x7F) | ((c->raster >> 1) & 0x80));
    case 0x12: return (c64u8)c->raster;
    case 0x16: return (c64u8)(c->vic[0x16] | 0xC0);
    case 0x18: return (c64u8)(c->vic[0x18] | 0x01);
    case 0x19: return (c64u8)(c->vic_irq | 0x70 | ((c->vic_irq & c->vic[0x1A] & 15) ? 0x80 : 0));
    case 0x1A: return (c64u8)(c->vic[0x1A] | 0xF0);
    case 0x1E: case 0x1F: v = c->vic[r]; c->vic[r] = 0; return v;
    }
    if (r >= 0x20 && r <= 0x2E) return (c64u8)(c->vic[r] | 0xF0);
    if (r > 0x2E) return 0xFF;
    return c->vic[r];
}

static void vic_write(struct c64 *c, int r, int v)
{
    switch (r) {
    case 0x11: c->vic[0x11] = (c64u8)v; c->irq_raster = (c->irq_raster & 0xFF) | ((v & 0x80) << 1); return;
    case 0x12: c->irq_raster = (c->irq_raster & 0x100) | v; return;
    case 0x19: c->vic_irq &= (c64u8)~(v & 15); return;
    case 0x1E: case 0x1F: return;
    }
    if (r < 0x2F) c->vic[r] = (c64u8)v;
}

/* =========================== CPU 6510 =========================== */
static const c64u8 cyc[256] = {
    7,6,2,8,3,3,5,5,3,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,3,2,2,2,3,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,5,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,6,2,6,4,4,4,4,2,5,2,5,5,5,5,5,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,5,2,5,4,4,4,4,2,4,2,4,4,4,4,4,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7
};

#define SETNZ(v) (c->p = (c64u8)((c->p & ~(FN | FZ)) | ((v) & 0x80) | (((v) & 0xFF) ? 0 : FZ)))
static void push(struct c64 *c, int v) { c->ram[0x100 + c->sp] = (c64u8)v; c->sp--; }
static int pull(struct c64 *c) { c->sp++; return c->ram[0x100 + c->sp]; }
static int fetch(struct c64 *c) { return rd(c, c->pc++); }
static int fetch16(struct c64 *c) { int l = fetch(c); return l | (fetch(c) << 8); }

static int extra;                               /* ciclo de mas por cruzar pagina */
static int a_zp(struct c64 *c) { return fetch(c); }
static int a_zpx(struct c64 *c) { return (fetch(c) + c->x) & 0xFF; }
static int a_zpy(struct c64 *c) { return (fetch(c) + c->y) & 0xFF; }
static int a_abs(struct c64 *c) { return fetch16(c); }
static int a_absi(struct c64 *c, int i) { int b = fetch16(c), a = (b + i) & 0xFFFF; if ((a ^ b) & 0x100) extra = 1; return a; }
static int a_indx(struct c64 *c) { int z = (fetch(c) + c->x) & 0xFF; return rd(c, z) | (rd(c, (z + 1) & 0xFF) << 8); }
static int a_indy(struct c64 *c)
{
    int z = fetch(c), b = rd(c, z) | (rd(c, (z + 1) & 0xFF) << 8), a = (b + c->y) & 0xFFFF;
    if ((a ^ b) & 0x100) extra = 1;
    return a;
}

static void op_adc(struct c64 *c, int v)
{
    int cf = c->p & FC, r;
    if (c->p & FD) {                            /* decimal, como el NMOS 6502 */
        int lo = (c->a & 15) + (v & 15) + cf, hi;
        if (lo > 9) lo += 6;
        hi = (c->a >> 4) + (v >> 4) + (lo > 15);
        c->p &= ~(FZ | FN | FV | FC);
        if (!((c->a + v + cf) & 0xFF)) c->p |= FZ;
        if (hi & 8) c->p |= FN;
        if (~(c->a ^ v) & (c->a ^ (hi << 4)) & 0x80) c->p |= FV;
        if (hi > 9) hi += 6;
        if (hi > 15) c->p |= FC;
        c->a = (c64u8)((hi << 4) | (lo & 15));
        return;
    }
    r = c->a + v + cf;
    c->p &= ~(FC | FV);
    if (r > 0xFF) c->p |= FC;
    if (~(c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
    c->a = (c64u8)r;
    SETNZ(c->a);
}

static void op_sbc(struct c64 *c, int v)
{
    int cf = c->p & FC, r = c->a - v - (1 - cf);
    if (c->p & FD) {
        int lo = (c->a & 15) - (v & 15) - (1 - cf), hi = (c->a >> 4) - (v >> 4);
        if (lo & 0x10) { lo -= 6; hi--; }
        if (hi & 0x10) hi -= 6;
        c->p &= ~(FC | FV | FN | FZ);
        if (r >= 0) c->p |= FC;
        if ((c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
        if (!(r & 0xFF)) c->p |= FZ;
        if (r & 0x80) c->p |= FN;
        c->a = (c64u8)((hi << 4) | (lo & 15));
        return;
    }
    c->p &= ~(FC | FV);
    if (r >= 0) c->p |= FC;
    if ((c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
    c->a = (c64u8)r;
    SETNZ(c->a);
}

static void op_cmp(struct c64 *c, int reg, int v)
{
    int r = reg - v;
    c->p &= ~FC;
    if (r >= 0) c->p |= FC;
    SETNZ(r);
}

/* las 8 operaciones del grupo 01 (ORA AND EOR ADC STA LDA CMP SBC) */
static void alu(struct c64 *c, int op, int v)
{
    switch (op) {
    case 0: c->a |= (c64u8)v; SETNZ(c->a); break;
    case 1: c->a &= (c64u8)v; SETNZ(c->a); break;
    case 2: c->a ^= (c64u8)v; SETNZ(c->a); break;
    case 3: op_adc(c, v); break;
    case 5: c->a = (c64u8)v; SETNZ(c->a); break;
    case 6: op_cmp(c, c->a, v); break;
    case 7: op_sbc(c, v); break;
    }
}

/* las 4 de desplazar (ASL ROL LSR ROR) y DEC/INC del grupo 10 */
static int rmw(struct c64 *c, int op, int v)
{
    int cf = c->p & FC;
    switch (op) {
    case 0: c->p = (c64u8)((c->p & ~FC) | (v >> 7)); v = (v << 1) & 0xFF; break;
    case 1: c->p = (c64u8)((c->p & ~FC) | (v >> 7)); v = ((v << 1) | cf) & 0xFF; break;
    case 2: c->p = (c64u8)((c->p & ~FC) | (v & 1)); v >>= 1; break;
    case 3: c->p = (c64u8)((c->p & ~FC) | (v & 1)); v = (v >> 1) | (cf << 7); break;
    case 6: v = (v - 1) & 0xFF; break;
    case 7: v = (v + 1) & 0xFF; break;
    }
    SETNZ(v);
    return v;
}

static void branch(struct c64 *c, int cond, int *cy)
{
    int d = (signed char)fetch(c);
    if (cond) {
        int n = (c->pc + d) & 0xFFFF;
        *cy += 1 + (((n ^ c->pc) & 0x100) ? 1 : 0);
        c->pc = (c64u16)n;
    }
}

static void interrupt(struct c64 *c, int vec, int brk)
{
    push(c, c->pc >> 8);
    push(c, c->pc & 0xFF);
    push(c, (c->p & ~FB) | FU | (brk ? FB : 0));
    c->p |= FI;
    c->pc = (c64u16)(rd(c, vec) | (rd(c, vec + 1) << 8));
}

/* una instruccion; devuelve los ciclos */
static int step(struct c64 *c)
{
    int op, cy, cc, aaa, bbb, a, v;
    if (c->jammed)
        return 2;
    op = fetch(c);
    cy = cyc[op];
    extra = 0;
    if (op == 0x89) { c->pc++; return cy; }             /* NOP #imm (en el hueco de "STA #") */
    cc = op & 3;
    aaa = op >> 5;
    bbb = (op >> 2) & 7;

    if (cc == 1 || (cc == 3 && op != 0xEB && op != 0x0B && op != 0x2B && op != 0x4B && op != 0x6B && op != 0x8B &&
                    op != 0xAB && op != 0xCB && op != 0x9B && op != 0xBB && op != 0x93 && op != 0x9F)) {
        /* direccionamiento del grupo 01 (y de los ilegales del grupo 11) */
        int yidx = cc == 3 && (aaa == 4 || aaa == 5);   /* SAX/LAX usan Y en vez de X */
        switch (bbb) {
        case 0: a = a_indx(c); break;
        case 1: a = a_zp(c); break;
        case 2: a = c->pc++; break;
        case 3: a = a_abs(c); break;
        case 4: a = a_indy(c); break;
        case 5: a = yidx ? a_zpy(c) : a_zpx(c); break;
        case 6: a = a_absi(c, c->y); break;
        default: a = a_absi(c, yidx ? c->y : c->x); break;
        }
        if (cc == 1) {
            if (aaa == 4) { wr(c, a, c->a); extra = 0; }
            else { alu(c, aaa, rd(c, a)); }
            return cy + extra;
        }
        /* ilegales: leer-modificar-escribir + operacion */
        switch (aaa) {
        case 4: wr(c, a, c->a & c->x); return cy;                             /* SAX */
        case 5: v = rd(c, a); c->a = c->x = (c64u8)v; SETNZ(v); return cy + extra;   /* LAX */
        }
        extra = 0;
        v = rd(c, a);
        if (aaa < 4) {
            v = rmw(c, aaa, v);
            wr(c, a, v);
            alu(c, aaa, v);                                                     /* SLO RLA SRE RRA */
        } else if (aaa == 6) {
            v = (v - 1) & 0xFF; wr(c, a, v); op_cmp(c, c->a, v);              /* DCP */
        } else {
            v = (v + 1) & 0xFF; wr(c, a, v); op_sbc(c, v);                    /* ISC */
        }
        return cy;
    }

    switch (op) {
    /* ---- grupo 10 ---- */
    case 0x0A: case 0x2A: case 0x4A: case 0x6A: c->a = (c64u8)rmw(c, aaa, c->a); return cy;
    case 0x06: case 0x26: case 0x46: case 0x66: case 0xC6: case 0xE6: a = a_zp(c); wr(c, a, rmw(c, aaa, rd(c, a))); return cy;
    case 0x16: case 0x36: case 0x56: case 0x76: case 0xD6: case 0xF6: a = a_zpx(c); wr(c, a, rmw(c, aaa, rd(c, a))); return cy;
    case 0x0E: case 0x2E: case 0x4E: case 0x6E: case 0xCE: case 0xEE: a = a_abs(c); wr(c, a, rmw(c, aaa, rd(c, a))); return cy;
    case 0x1E: case 0x3E: case 0x5E: case 0x7E: case 0xDE: case 0xFE: a = a_absi(c, c->x); wr(c, a, rmw(c, aaa, rd(c, a))); return cy;
    case 0x86: wr(c, a_zp(c), c->x); return cy;
    case 0x96: wr(c, a_zpy(c), c->x); return cy;
    case 0x8E: wr(c, a_abs(c), c->x); return cy;
    case 0xA2: c->x = (c64u8)fetch(c); SETNZ(c->x); return cy;
    case 0xA6: c->x = rd(c, a_zp(c)); SETNZ(c->x); return cy;
    case 0xB6: c->x = rd(c, a_zpy(c)); SETNZ(c->x); return cy;
    case 0xAE: c->x = rd(c, a_abs(c)); SETNZ(c->x); return cy;
    case 0xBE: c->x = rd(c, a_absi(c, c->y)); SETNZ(c->x); return cy + extra;
    case 0x8A: c->a = c->x; SETNZ(c->a); return cy;
    case 0xAA: c->x = c->a; SETNZ(c->x); return cy;
    case 0xCA: c->x--; SETNZ(c->x); return cy;
    case 0x9A: c->sp = c->x; return cy;
    case 0xBA: c->x = c->sp; SETNZ(c->x); return cy;
    case 0xEA: case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: return cy;
    case 0x80: case 0x82: case 0xC2: case 0xE2: c->pc++; return cy;          /* NOP #imm */
    case 0x9E: a = a_absi(c, c->y); wr(c, a, c->x & (((a >> 8) + 1) & 0xFF)); return cy;   /* SHX */
    /* ---- grupo 00 ---- */
    case 0x00: c->pc++; interrupt(c, 0xFFFE, 1); return cy;
    case 0x20: a = fetch16(c); c->pc--; push(c, c->pc >> 8); push(c, c->pc & 0xFF); c->pc = (c64u16)a; return cy;
    case 0x40: c->p = (c64u8)((pull(c) & ~FB) | FU); c->pc = (c64u16)pull(c); c->pc |= (c64u16)(pull(c) << 8); return cy;
    case 0x60: c->pc = (c64u16)pull(c); c->pc |= (c64u16)(pull(c) << 8); c->pc++; return cy;
    case 0x08: push(c, c->p | FB | FU); return cy;
    case 0x28: c->p = (c64u8)((pull(c) & ~FB) | FU); return cy;
    case 0x48: push(c, c->a); return cy;
    case 0x68: c->a = (c64u8)pull(c); SETNZ(c->a); return cy;
    case 0x10: branch(c, !(c->p & FN), &cy); return cy;
    case 0x30: branch(c, c->p & FN, &cy); return cy;
    case 0x50: branch(c, !(c->p & FV), &cy); return cy;
    case 0x70: branch(c, c->p & FV, &cy); return cy;
    case 0x90: branch(c, !(c->p & FC), &cy); return cy;
    case 0xB0: branch(c, c->p & FC, &cy); return cy;
    case 0xD0: branch(c, !(c->p & FZ), &cy); return cy;
    case 0xF0: branch(c, c->p & FZ, &cy); return cy;
    case 0x18: c->p &= ~FC; return cy;
    case 0x38: c->p |= FC; return cy;
    case 0x58: c->p &= ~FI; return cy;
    case 0x78: c->p |= FI; return cy;
    case 0xB8: c->p &= ~FV; return cy;
    case 0xD8: c->p &= ~FD; return cy;
    case 0xF8: c->p |= FD; return cy;
    case 0x98: c->a = c->y; SETNZ(c->a); return cy;
    case 0xA8: c->y = c->a; SETNZ(c->y); return cy;
    case 0x88: c->y--; SETNZ(c->y); return cy;
    case 0xC8: c->y++; SETNZ(c->y); return cy;
    case 0xE8: c->x++; SETNZ(c->x); return cy;
    case 0x24: case 0x2C:
        v = rd(c, op == 0x24 ? a_zp(c) : a_abs(c));
        c->p = (c64u8)((c->p & ~(FN | FV | FZ)) | (v & (FN | FV)) | ((v & c->a) ? 0 : FZ));
        return cy;
    case 0x4C: c->pc = (c64u16)fetch16(c); return cy;
    case 0x6C: a = fetch16(c); c->pc = (c64u16)(rd(c, a) | (rd(c, (a & 0xFF00) | ((a + 1) & 0xFF)) << 8)); return cy;
    case 0x84: wr(c, a_zp(c), c->y); return cy;
    case 0x94: wr(c, a_zpx(c), c->y); return cy;
    case 0x8C: wr(c, a_abs(c), c->y); return cy;
    case 0x9C: a = a_absi(c, c->x); wr(c, a, c->y & (((a >> 8) + 1) & 0xFF)); return cy;   /* SHY */
    case 0xA0: c->y = (c64u8)fetch(c); SETNZ(c->y); return cy;
    case 0xA4: c->y = rd(c, a_zp(c)); SETNZ(c->y); return cy;
    case 0xB4: c->y = rd(c, a_zpx(c)); SETNZ(c->y); return cy;
    case 0xAC: c->y = rd(c, a_abs(c)); SETNZ(c->y); return cy;
    case 0xBC: c->y = rd(c, a_absi(c, c->x)); SETNZ(c->y); return cy + extra;
    case 0xC0: op_cmp(c, c->y, fetch(c)); return cy;
    case 0xC4: op_cmp(c, c->y, rd(c, a_zp(c))); return cy;
    case 0xCC: op_cmp(c, c->y, rd(c, a_abs(c))); return cy;
    case 0xE0: op_cmp(c, c->x, fetch(c)); return cy;
    case 0xE4: op_cmp(c, c->x, rd(c, a_zp(c))); return cy;
    case 0xEC: op_cmp(c, c->x, rd(c, a_abs(c))); return cy;
    case 0x04: case 0x44: case 0x64: c->pc++; return cy;                         /* NOP zp */
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4: c->pc++; return cy;
    case 0x0C: c->pc += 2; return cy;
    case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC: a_absi(c, c->x); return cy + extra;
    /* ---- ilegales con inmediato y raros ---- */
    case 0x0B: case 0x2B: c->a &= (c64u8)fetch(c); SETNZ(c->a); c->p = (c64u8)((c->p & ~FC) | (c->a >> 7)); return cy;   /* ANC */
    case 0x4B: c->a &= (c64u8)fetch(c); c->a = (c64u8)rmw(c, 2, c->a); return cy;                                       /* ALR */
    case 0x6B: {                                                                                                         /* ARR */
        int cf = c->p & FC;
        c->a &= (c64u8)fetch(c);
        c->a = (c64u8)((c->a >> 1) | (cf << 7));
        SETNZ(c->a);
        c->p = (c64u8)((c->p & ~(FC | FV)) | ((c->a >> 6) & 1) | (((c->a >> 6) ^ (c->a >> 5)) & 1 ? FV : 0));
        return cy;
    }
    case 0x8B: c->a = (c64u8)((c->a | 0xEE) & c->x & fetch(c)); SETNZ(c->a); return cy;   /* XAA */
    case 0xAB: c->a = c->x = (c64u8)((c->a | 0xEE) & fetch(c)); SETNZ(c->a); return cy;  /* LXA */
    case 0xCB: v = fetch(c); a = (c->a & c->x) - v; c->p = (c64u8)((c->p & ~FC) | (a >= 0 ? FC : 0)); c->x = (c64u8)a; SETNZ(c->x); return cy;  /* SBX */
    case 0xEB: op_sbc(c, fetch(c)); return cy;
    case 0x9B: a = a_absi(c, c->y); c->sp = c->a & c->x; wr(c, a, c->sp & (((a >> 8) + 1) & 0xFF)); return cy;   /* TAS */
    case 0xBB: a = a_absi(c, c->y); c->a = c->x = c->sp = rd(c, a) & c->sp; SETNZ(c->a); return cy + extra;      /* LAS */
    case 0x93: a = a_indy(c); wr(c, a, c->a & c->x & (((a >> 8) + 1) & 0xFF)); return cy;                         /* SHA */
    case 0x9F: a = a_absi(c, c->y); wr(c, a, c->a & c->x & (((a >> 8) + 1) & 0xFF)); return cy;
    }
    /* lo que queda: 0x02, 0x12... los JAM: la CPU se traba (como la de verdad) */
    c->jammed = 1;
    c->pc--;
    return 2;
}

/* =========================== cuadro =========================== */
/* devuelve los ciclos que costo atender una interrupcion (0 si no hubo) */
static int irq_check(struct c64 *c)
{
    int nmi = ((c->cia2.icr_data & c->cia2.icr_mask & 0x1F) != 0) || c->restore, n = 0;
    if (nmi && !c->nmi_prev) {
        c->jammed = 0;
        interrupt(c, 0xFFFA, 0);
        n = 7;
    }
    c->nmi_prev = nmi;
    if (!(c->p & FI) && ((c->vic_irq & c->vic[0x1A] & 15) || (c->cia1.icr_data & c->cia1.icr_mask & 0x1F))) {
        interrupt(c, 0xFFFE, 0);
        n += 7;
    }
    return n;
}

static int budget;
static void cpu_run(struct c64 *c, int n)
{
    budget += n;
    while (budget > 0) {
        int k = irq_check(c);
        k += step(c);
        budget -= k;
        c->cycles += k;
        cia_tick(&c->cia1, k);
        cia_tick(&c->cia2, k);
    }
}

#define FIRST_LINE 15                   /* raster de la primera fila de la imagen */

static void draw_line(struct c64 *c, int line, c64u8 *fgmask)
{
    c64u8 *o = c->fb + (line - FIRST_LINE) * C64_W;
    int ecm = c->vic[0x11] & 0x40, bmm = c->vic[0x11] & 0x20, mcm = c->vic[0x16] & 0x10, i, b;
    int xs = c->vic[0x16] & 7, bg0 = c->vic[0x21] & 15;
    int screen = ((c->vic[0x18] >> 4) & 15) * 0x400, chars = ((c->vic[0x18] >> 1) & 7) * 0x800;
    int bitmap = (c->vic[0x18] & 8) ? 0x2000 : 0;
    (void)screen;
    for (i = 0; i < C64_W; i++) { o[i] = (c64u8)bg0; fgmask[i] = 0; }
    if (!c->display)
        return;
    for (i = 0; i < 40; i++) {
        int x0 = 32 + i * 8 + xs, code = c->vmline[i], col = c->cline[i], d;
        if (bmm) d = vread(c, bitmap + ((c->vcbase + i) & 0x3FF) * 8 + c->rc);
        else d = vread(c, chars + (ecm ? (code & 63) : code) * 8 + c->rc);
        if (ecm && bmm) { for (b = 0; b < 8; b++) o[x0 + b] = 0; continue; }   /* modos invalidos: negro */
        if (ecm && mcm) { for (b = 0; b < 8; b++) o[x0 + b] = 0; continue; }
        if (!bmm && !mcm) {                                 /* texto normal (y ECM) */
            int bg = ecm ? (c->vic[0x21 + (code >> 6)] & 15) : bg0;
            for (b = 0; b < 8; b++) {
                int on = (d >> (7 - b)) & 1;
                o[x0 + b] = (c64u8)(on ? col : bg);
                fgmask[x0 + b] = (c64u8)on;
            }
        } else if (!bmm && mcm && !(col & 8)) {             /* multicolor con el bit 3 apagado: normal */
            for (b = 0; b < 8; b++) {
                int on = (d >> (7 - b)) & 1;
                o[x0 + b] = (c64u8)(on ? (col & 7) : bg0);
                fgmask[x0 + b] = (c64u8)on;
            }
        } else if (bmm && !mcm) {                           /* bitmap hires */
            int fg = code >> 4, bg = code & 15;
            for (b = 0; b < 8; b++) {
                int on = (d >> (7 - b)) & 1;
                o[x0 + b] = (c64u8)(on ? fg : bg);
                fgmask[x0 + b] = (c64u8)on;
            }
        } else {                                            /* multicolor: pares de bits */
            for (b = 0; b < 4; b++) {
                int p = (d >> (6 - b * 2)) & 3, cc;
                if (bmm) cc = p == 0 ? bg0 : p == 1 ? code >> 4 : p == 2 ? (code & 15) : col;
                else cc = p == 0 ? bg0 : p == 1 ? (c->vic[0x22] & 15) : p == 2 ? (c->vic[0x23] & 15) : (col & 7);
                o[x0 + b * 2] = o[x0 + b * 2 + 1] = (c64u8)cc;
                fgmask[x0 + b * 2] = fgmask[x0 + b * 2 + 1] = (c64u8)(p >= 2);
            }
        }
    }
}

static void draw_sprites(struct c64 *c, int line, const c64u8 *fgmask)
{
    c64u8 *o = c->fb + (line - FIRST_LINE) * C64_W;
    c64u8 occ[C64_W + 64];
    int s, i, screen = ((c->vic[0x18] >> 4) & 15) * 0x400;
    int ss = 0, sb = 0;
    for (i = 0; i < C64_W + 64; i++) occ[i] = 0;
    for (s = 7; s >= 0; s--) {                          /* el 0 encima: se pinta al final */
        int sy = c->vic[1 + s * 2], ye = (c->vic[0x17] >> s) & 1, h = ye ? 42 : 21, row, xe, sx, ptr, d, w, b;
        int mc, col, prio;
        if (!((c->vic[0x15] >> s) & 1)) continue;
        row = (line - sy) & 0x1FF;
        if (row >= h) continue;
        if (ye) row >>= 1;
        xe = (c->vic[0x1D] >> s) & 1;
        sx = c->vic[s * 2] | (((c->vic[0x10] >> s) & 1) << 8);
        sx = sx - 24 + 32;
        if (sx >= C64_W) sx -= 504;                     /* coordenadas que dan la vuelta */
        ptr = vread(c, screen + 0x3F8 + s);
        d = (vread(c, ptr * 64 + row * 3) << 16) | (vread(c, ptr * 64 + row * 3 + 1) << 8) | vread(c, ptr * 64 + row * 3 + 2);
        mc = (c->vic[0x1C] >> s) & 1;
        col = c->vic[0x27 + s] & 15;
        prio = (c->vic[0x1B] >> s) & 1;
        w = xe ? 2 : 1;
        for (b = 0; b < 24; b++) {
            int pc, k;
            if (mc) {
                int p = (d >> (22 - (b & ~1))) & 3;
                if (!p) continue;
                pc = p == 1 ? (c->vic[0x25] & 15) : p == 2 ? col : (c->vic[0x26] & 15);
            } else {
                if (!((d >> (23 - b)) & 1)) continue;
                pc = col;
            }
            for (k = 0; k < w; k++) {
                int x = sx + b * w + k;
                if (x < 0 || x >= C64_W) continue;
                if (occ[x]) ss |= occ[x] | (1 << s);
                occ[x] |= (c64u8)(1 << s);
                if (fgmask[x]) sb |= 1 << s;
                if (!(prio && fgmask[x]))
                    o[x] = (c64u8)pc;
            }
        }
    }
    if (ss) { if (!c->vic[0x1E]) c->vic_irq |= 4; c->vic[0x1E] |= (c64u8)ss; }
    if (sb) { if (!c->vic[0x1F]) c->vic_irq |= 2; c->vic[0x1F] |= (c64u8)sb; }
}

static void draw_border(struct c64 *c, int line)
{
    c64u8 *o = c->fb + (line - FIRST_LINE) * C64_W;
    int bc = c->vic[0x20] & 15, rsel = c->vic[0x11] & 8, csel = c->vic[0x16] & 8, i;
    int top = rsel ? 51 : 55, bot = rsel ? 251 : 247;
    int l = csel ? 32 : 39, r = csel ? 352 : 343;
    if (line < top || line >= bot || !(c->vic[0x11] & 0x10)) {
        for (i = 0; i < C64_W; i++) o[i] = (c64u8)bc;
        return;
    }
    for (i = 0; i < l; i++) o[i] = (c64u8)bc;
    for (i = r; i < C64_W; i++) o[i] = (c64u8)bc;
}

void c64_frame(struct c64 *c)
{
    static c64u8 fgmask[C64_W + 16];
    int line, den = 0;
    sid_nuevo_cuadro(c);
    c->vcbase = 0;
    c->display = 0;
    for (line = 0; line < C64_LINES; line++) {
        int bad, cyc = C64_CYCLES;
        c->raster = line;
        if (line == c->irq_raster)
            c->vic_irq |= 1;
        if (line == 0x30)
            den = c->vic[0x11] & 0x10;
        bad = den && line >= 0x30 && line <= 0xF7 && (line & 7) == (c->vic[0x11] & 7);
        if (bad) {
            int i, screen = ((c->vic[0x18] >> 4) & 15) * 0x400;
            for (i = 0; i < 40; i++) {
                c->vmline[i] = vread(c, screen + ((c->vcbase + i) & 0x3FF));
                c->cline[i] = c->color[(c->vcbase + i) & 0x3FF];
            }
            c->display = 1;
            c->rc = 0;
            cyc -= 40;
            /* la CPU se para 40 ciclos mientras el VIC lee la pantalla, pero el reloj sigue: las CIA cuentan y el
             * tiempo del SID avanza (si no, todo lo que va con timers iba un 5% lento con la pantalla encendida) */
            c->cycles += 40;
            cia_tick(&c->cia1, 40);
            cia_tick(&c->cia2, 40);
        }
        cpu_run(c, cyc);
        if (line >= FIRST_LINE && line < FIRST_LINE + C64_H) {
            draw_line(c, line, fgmask);
            draw_sprites(c, line, fgmask);
            draw_border(c, line);
        }
        if (c->display) {
            if (c->rc == 7) { c->vcbase = (c->vcbase + 40) & 0x3FF; c->display = 0; }
            c->rc = (c->rc + 1) & 7;
        }
    }
    cia_tod(&c->cia1);
    cia_tod(&c->cia2);
    c->frame++;
}

/* =========================== arranque y entrada =========================== */
void c64_reset(struct c64 *c)
{
    mset(&c->vic, 0, sizeof c->vic);
    mset(&c->cia1, 0, sizeof c->cia1);
    mset(&c->cia2, 0, sizeof c->cia2);
    mset(c->sid, 0, sizeof c->sid);
    sid_reset(c);
    c->cia1.ta = c->cia1.tb = c->cia1.la = c->cia1.lb = 0xFFFF;
    c->cia2.ta = c->cia2.tb = c->cia2.la = c->cia2.lb = 0xFFFF;
    c->cia1.tod[3] = 1;
    c->port_ddr = 0x2F;
    c->port_dat = 0x37;
    c->vic_irq = 0;
    c->irq_raster = 0;
    c->sp = 0xFD;
    c->p = FI | FU;
    c->a = c->x = c->y = 0;
    c->jammed = 0;
    c->nmi_prev = 0;
    c->pc = (c64u16)(rd(c, 0xFFFC) | (rd(c, 0xFFFD) << 8));
}

void c64_init(struct c64 *c, const c64u8 *basic, const c64u8 *kernal, const c64u8 *chargen, c64u8 *fb)
{
    int i;
    mset(c, 0, sizeof *c);
    c->basic = basic;
    c->kernal = kernal;
    c->chargen = chargen;
    c->fb = fb;
    for (i = 0; i < 65536; i++)                     /* la RAM de un C64 arranca con este patron */
        c->ram[i] = (c64u8)((i & 0x40) ? 0xFF : 0x00);
    c64_reset(c);
}

void c64_key(struct c64 *c, int col, int row, int down)
{
    if (col < 0 || col > 7 || row < 0 || row > 7) return;
    if (down) c->keymat[col] |= (c64u8)(1 << row);
    else c->keymat[col] &= (c64u8)~(1 << row);
}

/* caracter -> tecla (sin shift o con shift) */
int c64_key_ascii(int ch, int *col, int *row, int *shift)
{
    static const char shifted[] = "!\"#$%&'()<>?[]";
    static const char shbase[]  = "1234567890,./:;";
    int i, j, k;
    *shift = 0;
    if (ch >= 'A' && ch <= 'Z') ch += 32;
    if (ch == '\n') ch = 13;
    if (ch == 127) ch = 8;
    for (k = 0; shifted[k]; k++)
        if (ch == shifted[k]) { ch = shbase[k]; *shift = 1; break; }
    if (ch == '^') { *col = 6; *row = 6; return 1; }
    for (i = 0; i < 8; i++) {
        /* fila 1 de cada columna */
        static const char rows[8][8] = {
            { 8, 13, 0, 0, 0, 0, 0, 0 },
            { '3', 'w', 'a', '4', 'z', 's', 'e', 0 },
            { '5', 'r', 'd', '6', 'c', 'f', 't', 'x' },
            { '7', 'y', 'g', '8', 'b', 'h', 'u', 'v' },
            { '9', 'i', 'j', '0', 'm', 'k', 'o', 'n' },
            { '+', 'p', 'l', '-', '.', ':', '@', ',' },
            { 0, '*', ';', 0, 0, '=', 0, '/' },
            { '1', 0, 0, '2', ' ', 0, 'q', 0 },
        };
        for (j = 0; j < 8; j++)
            if (rows[i][j] && rows[i][j] == ch) { *col = i; *row = j; return 1; }
    }
    return 0;
}

/* mete un .PRG: los dos primeros bytes son la direccion. Si es un programa de BASIC (en $0801) deja los punteros
 * de BASIC apuntando a su final, como LOAD, y basta escribir RUN. */
int c64_load_prg(struct c64 *c, const c64u8 *d, int n)
{
    int a, i, end;
    if (n < 3) return -1;
    a = d[0] | (d[1] << 8);
    end = a + n - 2;
    if (end > 0x10000) return -1;
    for (i = 2; i < n; i++)
        c->ram[a + i - 2] = d[i];
    if (a == 0x0801) {
        c->ram[0x2D] = c->ram[0x2F] = c->ram[0x31] = c->ram[0xAE] = (c64u8)end;
        c->ram[0x2E] = c->ram[0x30] = c->ram[0x32] = c->ram[0xAF] = (c64u8)(end >> 8);
    }
    return a;
}

#include "c64psid.c"
