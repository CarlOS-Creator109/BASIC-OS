/* c64psid.c - reproductor de .SID para el emulador de C64 (se incluye desde c64.c).
 *
 * Una PSID trae su rutina de musica y dos direcciones: init (con el numero de cancion en A) y play, que hay que
 * llamar 50 veces por segundo (VBI) o al ritmo del timer A de la CIA1 si la cancion va "con la CIA" (lo deja
 * programado su init). Aqui no corre el C64 entero: se llama a cada rutina como un JSR, con una direccion de
 * vuelta trampa ($0001, que nunca se ejecuta), y las escrituras al SID llevan su ciclo dentro del cuadro para
 * que suenen en su momento. El puerto $01 se pone como dice el formato: $37 si la rutina esta por debajo de
 * $A000, $36 hasta $CFFF y $35 encima (sin ROMs, con E/S).
 *
 * Las que no tienen play (play = 0) y las RSID ponen su propia interrupcion: para esas si se arranca el C64
 * con el KERNAL, se llama a init (o se salta a ella, en las RSID) y despues corre la maquina entera. */

#define PSID_TRAMPA 0x0001
#define PSID_LAZO   0x0100                  /* JMP $0100: donde espera la CPU en las que van por interrupcion */

static unsigned be16(const c64u8 *d) { return (unsigned)d[0] << 8 | d[1]; }

static void copia_txt(char *o, const c64u8 *s)
{
    int i;
    for (i = 0; i < 32 && s[i]; i++) o[i] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '?';
    o[i] = 0;
}

int c64_psid_open(const c64u8 *d, int n, struct c64psid *p)
{
    unsigned off;
    mset(p, 0, sizeof *p);
    if (n < 0x78 || d[1] != 'S' || d[2] != 'I' || d[3] != 'D' || (d[0] != 'P' && d[0] != 'R'))
        return -1;
    p->rsid = d[0] == 'R';
    p->version = (int)be16(d + 4);
    off = be16(d + 6);
    if (off < 0x76 || off + 2 > (unsigned)n) return -1;
    p->carga = (c64u16)be16(d + 8);
    p->init = (c64u16)be16(d + 10);
    p->play = (c64u16)be16(d + 12);
    p->canciones = (int)be16(d + 14);
    p->inicial = (int)be16(d + 16);
    p->velocidad = (c64u32)be16(d + 18) << 16 | be16(d + 20);
    copia_txt(p->nombre, d + 22);
    copia_txt(p->autor, d + 54);
    copia_txt(p->publicado, d + 86);
    p->datos = d + off;
    p->ndatos = n - (int)off;
    if (!p->carga) {                        /* la direccion va en los 2 primeros bytes de los datos */
        if (p->ndatos < 3) return -1;
        p->carga = (c64u16)(p->datos[0] | p->datos[1] << 8);
        p->datos += 2;
        p->ndatos -= 2;
    }
    if (p->carga + p->ndatos > 0x10000) p->ndatos = 0x10000 - p->carga;
    if (!p->init) p->init = p->carga;
    if (p->canciones < 1) p->canciones = 1;
    if (p->canciones > 256) p->canciones = 256;
    if (p->inicial < 1 || p->inicial > p->canciones) p->inicial = 1;
    return 0;
}

static int banco_de(unsigned a)
{
    if (a < 0xA000) return 0x37;
    if (a < 0xD000) return 0x36;
    return 0x35;
}

/* JSR a addr con A = a; vuelve cuando la rutina hace su RTS (o al gastar 'tope' ciclos). 0 = volvio. */
static int psid_llamar(struct c64 *c, unsigned addr, int a, long tope)
{
    c->port_ddr = 0x2F;
    c->port_dat = (c64u8)banco_de(addr);
    c->ram[0x100 + c->sp] = 0; c->sp--;    /* vuelta a $0000+1 = la trampa */
    c->ram[0x100 + c->sp] = 0; c->sp--;
    c->pc = (c64u16)addr;
    c->a = (c64u8)a;
    c->x = c->y = 0;
    c->p |= FI;
    c->jammed = 0;
    while (tope > 0) {
        int k = step(c);
        c->cycles += k;
        cia_tick(&c->cia1, k);
        cia_tick(&c->cia2, k);
        tope -= k;
        if (c->pc == PSID_TRAMPA) return 0;
        if (c->jammed) break;
    }
    c->sp = 0xFF;                           /* no volvio: la pila queda limpia para la siguiente */
    return -1;
}

static void psid_cargar(struct c64 *c, const struct c64psid *p)
{
    int i;
    for (i = 0; i < p->ndatos; i++) c->ram[p->carga + i] = p->datos[i];
}

void c64_psid_cancion(struct c64 *c, struct c64psid *p, int n)
{
    int maquina = p->rsid || !p->play;
    if (n < 1 || n > p->canciones) n = p->inicial;
    p->cancion = n;
    p->cia = (n <= 32 && (p->velocidad >> (n - 1)) & 1) || p->rsid;
    c64_reset(c);
    if (maquina) {                          /* arrancar el C64 de verdad: el KERNAL deja sus vectores */
        int f;
        for (f = 0; f < 150; f++) c64_frame(c);
        c->slog_n = 0;
    }
    c->cia1.la = c->cia1.ta = 0x4025;       /* el timer como lo deja el KERNAL (60 Hz) por si init no lo toca */
    c->cia1.cra |= 1;
    psid_cargar(c, p);
    c->sp = 0xFF;
    if (p->rsid) {                          /* RSID: init no tiene por que volver; el C64 sigue desde ahi */
        c->port_ddr = 0x2F;
        c->port_dat = (c64u8)banco_de(p->init);
        c->pc = p->init;
        c->a = (c64u8)(n - 1);
        c->p &= ~FI;
        p->acc = 0;
        return;
    }
    psid_llamar(c, p->init, n - 1, 2000000);
    if (!p->play) {                         /* puso su interrupcion: la CPU espera en un JMP y el C64 corre */
        c->ram[PSID_LAZO] = 0x4C; c->ram[PSID_LAZO + 1] = PSID_LAZO & 0xFF; c->ram[PSID_LAZO + 2] = PSID_LAZO >> 8;
        c->pc = PSID_LAZO;
        c->p &= ~FI;
    }
    p->acc = 0;
}

void c64_psid_cuadro(struct c64 *c, struct c64psid *p)
{
    long long cyc0;
    unsigned per;
    if (p->rsid || !p->play) { c64_frame(c); return; }
    sid_nuevo_cuadro(c);
    cyc0 = c->cycles;
    per = p->cia ? (unsigned)c->cia1.la + 1 : C64_FRAME_CYC;
    if (per < 500) per = 500;               /* nadie toca a mas de ~2 kHz; evita colgarse con un timer roto */
    while (p->acc < C64_FRAME_CYC) {
        if (c->cycles < cyc0 + p->acc) {    /* hasta el momento de la llamada no pasa nada (salvo las CIA) */
            int hueco = (int)(cyc0 + p->acc - c->cycles);
            cia_tick(&c->cia1, hueco);
            cia_tick(&c->cia2, hueco);
            c->cycles = cyc0 + p->acc;
        }
        psid_llamar(c, p->play, 0, C64_FRAME_CYC);
        p->acc += per;
    }
    p->acc -= C64_FRAME_CYC;
    if (c->cycles < cyc0 + C64_FRAME_CYC) c->cycles = cyc0 + C64_FRAME_CYC;
    c->frame++;
}
