/* midisyn.h - sintetizador y lector de archivos MIDI (SMF tipo 0 y 1) para MIDI.APP, sin bancos de sonido.
 * C puro y sin la kapi: tools/miditest.c lo usa en Linux para escuchar el resultado en un WAV.
 *
 * El sonido: cada familia de instrumentos General MIDI (programa / 8: piano, organo, guitarra, bajo, cuerdas...)
 * tiene una onda (seno, triangulo, sierra, cuadrada, pulso) y una envolvente ADSR. El canal 10 es la bateria: bombo
 * y toms con un seno que baja de tono, caja y platillos con ruido. Volumen (CC7), expresion (CC11), sostenido (CC64),
 * pan (CC10) y pitch bend (+-2 semitonos). 24 voces; si faltan se reusa la mas vieja. Todo con enteros.
 * Salida: estereo s16 a MS_RATE Hz. GPL-3.0-or-later. */
#ifndef MIDISYN_H
#define MIDISYN_H

#define MS_RATE   22050
#define MS_VOCES  24
#define MS_PISTAS 64

typedef unsigned char      ms_u8;
typedef unsigned int       ms_u32;
typedef unsigned long long ms_u64;

static const ms_u32 ms_inc[128] = {
    0x00184CBBu, 0x0019BEA3u, 0x001B4689u, 0x001CE5BDu, 0x001E9DA2u, 0x00206FAEu,
    0x00225D72u, 0x00246891u, 0x002692CCu, 0x0028DDFCu, 0x002B4C16u, 0x002DDF2Eu,
    0x00309977u, 0x00337D46u, 0x00368D12u, 0x0039CB7Au, 0x003D3B43u, 0x0040DF5Du,
    0x0044BAE3u, 0x0048D122u, 0x004D2598u, 0x0051BBF7u, 0x0056982Bu, 0x005BBE5Bu,
    0x006132EEu, 0x0066FA8Bu, 0x006D1A25u, 0x007396F5u, 0x007A7687u, 0x0081BEBAu,
    0x008975C6u, 0x0091A245u, 0x009A4B30u, 0x00A377EEu, 0x00AD3057u, 0x00B77CB7u,
    0x00C265DBu, 0x00CDF517u, 0x00DA3449u, 0x00E72DE9u, 0x00F4ED0Du, 0x01037D73u,
    0x0112EB8Du, 0x01234489u, 0x01349660u, 0x0146EFDDu, 0x015A60ADu, 0x016EF96Eu,
    0x0184CBB7u, 0x019BEA2Eu, 0x01B46893u, 0x01CE5BD3u, 0x01E9DA1Au, 0x0206FAE6u,
    0x0225D71Au, 0x02468913u, 0x02692CC0u, 0x028DDFB9u, 0x02B4C15Bu, 0x02DDF2DCu,
    0x0309976Eu, 0x0337D45Bu, 0x0368D125u, 0x039CB7A6u, 0x03D3B434u, 0x040DF5CDu,
    0x044BAE34u, 0x048D1225u, 0x04D2597Fu, 0x051BBF73u, 0x056982B5u, 0x05BBE5B7u,
    0x06132EDCu, 0x066FA8B7u, 0x06D1A24Au, 0x07396F4Bu, 0x07A76869u, 0x081BEB99u,
    0x08975C67u, 0x091A244Au, 0x09A4B2FFu, 0x0A377EE6u, 0x0AD3056Bu, 0x0B77CB6Eu,
    0x0C265DB8u, 0x0CDF516Eu, 0x0DA34494u, 0x0E72DE96u, 0x0F4ED0D2u, 0x1037D732u,
    0x112EB8CFu, 0x12344895u, 0x134965FDu, 0x146EFDCBu, 0x15A60AD5u, 0x16EF96DDu,
    0x184CBB70u, 0x19BEA2DBu, 0x1B468929u, 0x1CE5BD2Cu, 0x1E9DA1A4u, 0x206FAE65u,
    0x225D719Du, 0x24689129u, 0x2692CBFBu, 0x28DDFB97u, 0x2B4C15ABu, 0x2DDF2DB9u,
    0x309976DFu, 0x337D45B6u, 0x368D1251u, 0x39CB7A59u, 0x3D3B4348u, 0x40DF5CC9u,
    0x44BAE33Au, 0x48D12253u, 0x4D2597F5u, 0x51BBF72Du, 0x56982B55u, 0x5BBE5B72u,
    0x6132EDBEu, 0x66FA8B6Cu, 0x6D1A24A2u, 0x7396F4B2u, 0x7A768690u, 0x81BEB993u,
    0x8975C675u, 0x91A244A5u,
};
static const short ms_seno[256] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739,
    9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811,
    25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
    32609, 32678, 32728, 32757, 32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
    32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268,
    28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151,
    15446, 14732, 14010, 13279, 12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179,
    6393, 5602, 4808, 4011, 3212, 2410, 1608, 804, 0, -804, -1608, -2410,
    -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159,
    -20787, -21403, -22005, -22594, -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790,
    -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113,
    -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580,
    -31356, -31113, -30852, -30571, -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683,
    -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731, -23170, -22594, -22005, -21403,
    -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011,
    -3212, -2410, -1608, -804,
};

/* por familia (programa / 8): onda, ataque ms, caida ms, sostenido 0..255, relajacion ms */
enum { O_SENO, O_TRI, O_SIERRA, O_CUAD, O_PULSO };
static const struct { ms_u8 onda; unsigned short a, d; ms_u8 s; unsigned short r; } ms_fam[16] = {
    { O_TRI,     2, 900,  70, 250 },   /* piano */
    { O_SENO,    1, 500,   0, 200 },   /* percusion cromatica (campanas, xilofono) */
    { O_CUAD,    6,   0, 255,  60 },   /* organo */
    { O_SIERRA,  2, 600,  60, 180 },   /* guitarra */
    { O_TRI,     3, 400, 150, 120 },   /* bajo */
    { O_SIERRA, 90,   0, 230, 300 },   /* cuerdas */
    { O_SIERRA,110,   0, 220, 350 },   /* conjunto, coros */
    { O_SIERRA, 30, 120, 200, 140 },   /* metales */
    { O_PULSO,  20,   0, 220, 120 },   /* lengueta (sax, clarinete) */
    { O_SENO,   35,   0, 230, 140 },   /* flauta, silbato */
    { O_CUAD,    4,   0, 230,  90 },   /* sintetizador solista */
    { O_TRI,   220,   0, 230, 450 },   /* sintetizador de fondo */
    { O_SIERRA, 60,   0, 180, 350 },   /* efectos de sintetizador */
    { O_PULSO,   4, 350,  70, 160 },   /* etnicos (sitar, banjo) */
    { O_SENO,    1, 250,   0, 100 },   /* percusivos */
    { O_SIERRA, 10,   0, 150, 220 },   /* efectos */
};
static const char *const ms_fam_nom[16] = {
    "PIANO", "CAMPANAS", "ORGANO", "GUITARRA", "BAJO", "CUERDAS", "CONJUNTO", "METALES",
    "LENGUETA", "FLAUTA", "SOLISTA", "FONDO", "EFECTOS", "ETNICO", "PERCUSIVO", "SONIDOS" };

enum { E_NADA, E_ATAQUE, E_CAIDA, E_SOST, E_SUELTA };
struct ms_voz {
    ms_u8 etapa, canal, nota, vel, onda, tambor, pedal;   /* pedal: la soltaron con el sostenido puesto */
    ms_u32 fase, inc, ruido;
    int env, dA, dD, sost, dR;                 /* envolvente en 0..(1<<20) */
    int cae, dcae;                             /* tambores: tono que baja (en inc) y por cuanto */
    ms_u32 edad;
    int prev;                                  /* ruido filtrado (platillos) */
};
struct ms_canal { ms_u8 prog, vol, expr, pan, pedal; int bend; int nivel; };

struct ms_pista { const ms_u8 *p, *fin; ms_u32 tick; ms_u8 corrida; ms_u8 viva; };

struct midisyn {
    /* el archivo */
    const ms_u8 *dat; ms_u32 len;
    int division, npistas;
    struct ms_pista pista[MS_PISTAS];
    /* el reloj: la muestra del siguiente evento en 48.16 */
    ms_u32 tempo;                              /* us por negra */
    ms_u32 ult_tick; ms_u64 ult_smp, spt;      /* spt: muestras por tick en 16.16 */
    ms_u64 pos;                                /* muestras ya sacadas */
    ms_u64 total;                              /* duracion en muestras (de un recorrido en seco) */
    int fin;
    /* el sonido */
    struct ms_voz voz[MS_VOCES];
    struct ms_canal canal[16];
    ms_u32 reloj;
    char titulo[64];
};

static ms_u32 ms_be32(const ms_u8 *p) { return (ms_u32)p[0] << 24 | (ms_u32)p[1] << 16 | (ms_u32)p[2] << 8 | p[3]; }
static ms_u32 ms_vlq(const ms_u8 **pp, const ms_u8 *fin)
{
    ms_u32 v = 0;
    int k;
    for (k = 0; k < 4 && *pp < fin; k++) {
        ms_u8 c = *(*pp)++;
        v = v << 7 | (c & 0x7F);
        if (!(c & 0x80)) break;
    }
    return v;
}
static int ms_ms(int ms) { return ms * (MS_RATE / 100) / 10; }       /* milisegundos -> muestras */

static void ms_spt(struct midisyn *m)
{
    m->spt = ((ms_u64)m->tempo * MS_RATE << 16) / ((ms_u64)m->division * 1000000u);
}

static void ms_reinicia(struct midisyn *m)
{
    int i;
    ms_u32 off = 14;
    m->npistas = 0;
    for (i = 0; i < MS_PISTAS && off + 8 <= m->len; ) {
        ms_u32 l = ms_be32(m->dat + off + 4);
        if (off + 8 + l > m->len) l = m->len - off - 8;
        if (m->dat[off] == 'M' && m->dat[off + 1] == 'T' && m->dat[off + 2] == 'r' && m->dat[off + 3] == 'k') {
            struct ms_pista *t = &m->pista[i++];
            t->p = m->dat + off + 8;
            t->fin = t->p + l;
            t->corrida = 0;
            t->viva = 1;
            t->tick = ms_vlq(&t->p, t->fin);
        }
        off += 8 + l;
    }
    m->npistas = i;
    m->tempo = 500000;
    ms_spt(m);
    m->ult_tick = 0;
    m->ult_smp = 0;
    m->pos = 0;
    m->fin = 0;
    for (i = 0; i < MS_VOCES; i++) m->voz[i].etapa = E_NADA;
    for (i = 0; i < 16; i++) {
        m->canal[i].prog = 0; m->canal[i].vol = 100; m->canal[i].expr = 127; m->canal[i].pan = 64;
        m->canal[i].pedal = 0; m->canal[i].bend = 0; m->canal[i].nivel = 0;
    }
}

/* abre el archivo (que tiene que seguir en memoria): 0 = bien */
static int ms_abre(struct midisyn *m, const ms_u8 *dat, ms_u32 len);

/* la pista con el siguiente evento (-1 = se acabo) */
static int ms_siguiente(struct midisyn *m)
{
    int i, b = -1;
    for (i = 0; i < m->npistas; i++)
        if (m->pista[i].viva && (b < 0 || m->pista[i].tick < m->pista[b].tick)) b = i;
    return b;
}
static ms_u64 ms_muestra_de(const struct midisyn *m, ms_u32 tick)  /* en 48.16 */
{
    return m->ult_smp + (ms_u64)(tick - m->ult_tick) * m->spt;
}

static void ms_inc_voz(struct midisyn *m, struct ms_voz *v)
{
    int n = v->nota, b = m->canal[v->canal].bend;              /* -8192..8191 = -2..+2 semitonos */
    ms_u32 a = ms_inc[n], o;
    if (v->tambor) return;
    if (b > 0) { o = ms_inc[n + 2 > 127 ? 127 : n + 2]; v->inc = a + (ms_u32)((ms_u64)(o - a) * (ms_u32)b / 8192u); }
    else if (b < 0) { o = ms_inc[n < 2 ? 0 : n - 2]; v->inc = a - (ms_u32)((ms_u64)(a - o) * (ms_u32)-b / 8192u); }
    else v->inc = a;
}

static void ms_nota_on(struct midisyn *m, int ch, int nota, int vel)
{
    struct ms_voz *v = 0;
    int i;
    ms_u32 vieja = 0;
    for (i = 0; i < MS_VOCES; i++)                              /* una libre, o la mas vieja */
        if (m->voz[i].etapa == E_NADA) { v = &m->voz[i]; break; }
    if (!v)
        for (i = 0; i < MS_VOCES; i++)
            if (!v || m->reloj - m->voz[i].edad > vieja) { v = &m->voz[i]; vieja = m->reloj - m->voz[i].edad; }
    v->canal = (ms_u8)ch; v->nota = (ms_u8)nota; v->vel = (ms_u8)vel; v->edad = m->reloj; v->pedal = 0;
    v->fase = 0; v->env = 0; v->prev = 0; v->ruido = 0x1234567u ^ (ms_u32)(nota * 7919);
    v->tambor = ch == 9;
    if (v->tambor) {
        /* bombo 35-36, toms 41-50 (pares de 41,43,45,47,48,50): seno que cae; caja 38/40, palmas 39: ruido + tono;
         * charles 42/44: ruido corto; charles abierto 46, platillos 49-59: ruido largo */
        int largo = 120, tono = 0, ruido = 1;
        if (nota == 35 || nota == 36) { tono = 150; largo = 220; ruido = 0; }
        else if (nota == 41 || nota == 43 || nota == 45 || nota == 47 || nota == 48 || nota == 50) { tono = 90 + (nota - 41) * 18; largo = 260; ruido = 0; }
        else if (nota == 38 || nota == 40 || nota == 39) { tono = 190; largo = 170; ruido = 1; }
        else if (nota == 42 || nota == 44) { largo = 50; ruido = 2; }
        else if (nota == 46) { largo = 300; ruido = 2; }
        else if (nota >= 49 && nota <= 59) { largo = 900; ruido = 2; }
        v->onda = (ms_u8)ruido;                                  /* en tambores: 0 seno, 1 ruido + tono, 2 ruido fino */
        v->inc = tono ? (ms_u32)((ms_u64)tono * 4294967296ull / MS_RATE) : 0;
        v->cae = (int)(v->inc / 2u);
        v->dcae = v->cae / (ms_ms(largo) + 1);
        v->etapa = E_CAIDA;
        v->env = 1 << 20;
        v->dD = (1 << 20) / (ms_ms(largo) + 1);
        v->sost = 0;
        v->dR = v->dD;
        return;
    }
    {
        int f = m->canal[ch].prog >> 3;
        v->onda = ms_fam[f].onda;
        v->dA = (1 << 20) / (ms_ms(ms_fam[f].a) + 1);
        v->sost = (int)ms_fam[f].s << 12;
        v->dD = ms_fam[f].d ? ((1 << 20) - v->sost) / (ms_ms(ms_fam[f].d) + 1) : (1 << 20);
        if (v->dD < 1) v->dD = 1;
        v->dR = (1 << 20) / (ms_ms(ms_fam[f].r) + 1);
        v->etapa = E_ATAQUE;
        ms_inc_voz(m, v);
    }
}

static void ms_nota_off(struct midisyn *m, int ch, int nota)
{
    int i;
    for (i = 0; i < MS_VOCES; i++) {
        struct ms_voz *v = &m->voz[i];
        if (v->etapa == E_NADA || v->etapa == E_SUELTA || v->canal != ch || v->nota != nota || v->tambor) continue;
        if (m->canal[ch].pedal) v->pedal = 1;
        else v->etapa = E_SUELTA;
    }
}

static void ms_evento(struct midisyn *m, struct ms_pista *t)
{
    ms_u8 st;
    if (t->p >= t->fin) { t->viva = 0; return; }
    st = *t->p;
    if (st & 0x80) t->p++; else st = t->corrida;                 /* estado corrido */
    if (st < 0x80) { t->viva = 0; return; }
    if (st < 0xF0) {
        int ch = st & 15, a = t->p < t->fin ? t->p[0] : 0, b = 0;
        t->corrida = st;
        if ((st & 0xE0) == 0xC0) t->p += 1;                     /* programa y presion de canal: 1 dato */
        else { b = t->p + 1 < t->fin ? t->p[1] : 0; t->p += 2; }
        switch (st & 0xF0) {
        case 0x90: if (b) { ms_nota_on(m, ch, a & 127, b & 127); break; } /* vel 0 = soltar */
                   /* fallthrough */
        case 0x80: ms_nota_off(m, ch, a & 127); break;
        case 0xB0:
            if (a == 7) m->canal[ch].vol = (ms_u8)b;
            else if (a == 11) m->canal[ch].expr = (ms_u8)b;
            else if (a == 10) m->canal[ch].pan = (ms_u8)b;
            else if (a == 64) {
                int i;
                m->canal[ch].pedal = b >= 64;
                if (b < 64)
                    for (i = 0; i < MS_VOCES; i++)
                        if (m->voz[i].pedal && m->voz[i].canal == ch && m->voz[i].etapa != E_NADA) m->voz[i].etapa = E_SUELTA;
            } else if (a == 120 || a == 123) {                  /* todo callado */
                int i;
                for (i = 0; i < MS_VOCES; i++) if (m->voz[i].canal == ch && m->voz[i].etapa != E_NADA) m->voz[i].etapa = E_SUELTA;
            }
            break;
        case 0xC0: m->canal[ch].prog = (ms_u8)(a & 127); break;
        case 0xE0: {
            int i;
            m->canal[ch].bend = ((b & 127) << 7 | (a & 127)) - 8192;
            for (i = 0; i < MS_VOCES; i++) if (m->voz[i].canal == ch && m->voz[i].etapa != E_NADA) ms_inc_voz(m, &m->voz[i]);
            break; }
        }
    } else if (st == 0xFF) {                                     /* meta */
        ms_u8 tipo = t->p < t->fin ? *t->p++ : 0;
        ms_u32 l = ms_vlq(&t->p, t->fin);
        if (t->p + l > t->fin) l = (ms_u32)(t->fin - t->p);
        if (tipo == 0x51 && l == 3) {                            /* tempo: se cambia el paso del reloj desde aqui */
            m->ult_smp = ms_muestra_de(m, t->tick);
            m->ult_tick = t->tick;
            m->tempo = (ms_u32)t->p[0] << 16 | (ms_u32)t->p[1] << 8 | t->p[2];
            if (!m->tempo) m->tempo = 500000;
            ms_spt(m);
        } else if (tipo == 0x03 && !m->titulo[0]) {               /* nombre de la primera pista: el titulo */
            ms_u32 k;
            for (k = 0; k < l && k < sizeof m->titulo - 1; k++) {
                ms_u8 c = t->p[k];
                m->titulo[k] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c >= 32 && c < 127 ? c : ' ');
            }
            m->titulo[k] = 0;
        } else if (tipo == 0x2F) {
            t->viva = 0;
        }
        t->p += l;
    } else if (st == 0xF0 || st == 0xF7) {                       /* sysex: se salta */
        ms_u32 l = ms_vlq(&t->p, t->fin);
        t->p += l > (ms_u32)(t->fin - t->p) ? (ms_u32)(t->fin - t->p) : l;
    } else {
        t->viva = 0;
    }
    if (t->viva && t->p < t->fin) t->tick += ms_vlq(&t->p, t->fin);
    else t->viva = 0;
}

static int ms_onda(struct ms_voz *v)
{
    ms_u32 f = v->fase;
    switch (v->onda) {
    case O_SENO:   return ms_seno[f >> 24];
    case O_TRI:    return (int)(f >> 31 ? (0xFFFFFFFFu - f) >> 15 : f >> 15) - 32768;
    case O_SIERRA: return (int)(f >> 16) - 32768;
    case O_CUAD:   return f >> 31 ? 24000 : -24000;
    default:       return (f >> 30) == 0 ? 24000 : -24000;      /* pulso del 25 % */
    }
}

/* n cuadros estereo en out. Devuelve los que saco (menos de n solo al acabarse el archivo) */
static int ms_render(struct midisyn *m, short *out, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        int i, izq = 0, der = 0;
        for (;;) {                                               /* los eventos que tocan en esta muestra */
            int p = ms_siguiente(m);
            if (p < 0) { if (!m->fin) m->fin = 1; break; }
            if ((ms_muestra_de(m, m->pista[p].tick) >> 16) > m->pos) break;
            ms_evento(m, &m->pista[p]);
        }
        if (m->fin) {                                            /* que se apaguen las colas */
            int vivas = 0;
            for (i = 0; i < MS_VOCES; i++) if (m->voz[i].etapa != E_NADA) { vivas = 1; if (m->voz[i].etapa != E_SUELTA) m->voz[i].etapa = E_SUELTA; }
            if (!vivas) { m->fin = 2; break; }
        }
        for (i = 0; i < MS_VOCES; i++) {
            struct ms_voz *v = &m->voz[i];
            struct ms_canal *c;
            int s, a;
            if (v->etapa == E_NADA) continue;
            switch (v->etapa) {                                  /* la envolvente */
            case E_ATAQUE: v->env += v->dA; if (v->env >= 1 << 20) { v->env = 1 << 20; v->etapa = E_CAIDA; } break;
            case E_CAIDA:  v->env -= v->dD; if (v->env <= v->sost) { v->env = v->sost; v->etapa = v->sost ? E_SOST : E_NADA; } break;
            case E_SUELTA: v->env -= v->dR; if (v->env <= 0) { v->env = 0; v->etapa = E_NADA; } break;
            }
            if (v->etapa == E_NADA) continue;
            if (v->tambor) {
                int r;
                v->ruido ^= v->ruido << 13; v->ruido ^= v->ruido >> 17; v->ruido ^= v->ruido << 5;
                r = (int)(v->ruido >> 16) - 32768;
                if (v->onda == 0) s = ms_seno[v->fase >> 24];
                else if (v->onda == 1) s = (ms_seno[v->fase >> 24] + r) / 2;
                else { s = r - v->prev; v->prev = r; s /= 2; }            /* ruido sin graves: platillos */
                if (v->inc > (ms_u32)v->dcae && v->inc - (ms_u32)v->dcae > (ms_u32)v->cae / 3) v->inc -= (ms_u32)v->dcae;
            } else
                s = ms_onda(v);
            v->fase += v->inc;
            c = &m->canal[v->canal];
            a = (v->env >> 5) * v->vel / 127;                    /* 0..32767 */
            a = a * c->vol / 127 * c->expr / 127;
            s = (int)((long long)s * a >> 15) / 5;               /* cabe holgado con unas 6 voces fuertes */
            izq += s * (128 - c->pan) / 128;
            der += s * c->pan / 128;
            if (c->nivel < (s < 0 ? -s : s)) c->nivel = s < 0 ? -s : s;
        }
        if (m->fin == 2) break;
        if (izq > 32767) izq = 32767;
        if (izq < -32767) izq = -32767;
        if (der > 32767) der = 32767;
        if (der < -32767) der = -32767;
        out[k * 2] = (short)izq;
        out[k * 2 + 1] = (short)der;
        m->pos++;
        m->reloj++;
    }
    return k;
}

static int ms_abre(struct midisyn *m, const ms_u8 *dat, ms_u32 len)
{
    if (len < 14 || dat[0] != 'M' || dat[1] != 'T' || dat[2] != 'h' || dat[3] != 'd') return -1;
    m->dat = dat;
    m->len = len;
    m->division = dat[12] << 8 | dat[13];
    if (m->division <= 0 || m->division >= 0x8000) m->division = 96;    /* SMPTE: no se soporta, se aproxima */
    m->titulo[0] = 0;
    ms_reinicia(m);
    if (!m->npistas) return -1;
    /* cuanto dura: un recorrido en seco por los eventos, sin sintetizar */
    for (;;) {
        int p = ms_siguiente(m);
        if (p < 0) break;
        m->pos = ms_muestra_de(m, m->pista[p].tick) >> 16;
        ms_evento(m, &m->pista[p]);
    }
    m->total = m->pos;
    ms_reinicia(m);
    return 0;
}
#endif
