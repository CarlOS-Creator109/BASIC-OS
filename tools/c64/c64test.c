/* c64test.c - prueba del nucleo en Linux, sin BOS:
 *   cc -O2 c64.c c64test.c -o /tmp/c64test
 *   /tmp/c64test [PRG] ["texto a teclear"] [segundos]
 *   /tmp/c64test X.SID [cancion] [segundos]          (reproductor de .SID: solo el sonido)
 * Arranca con las ROMs de roms/, carga el PRG (si hay), teclea el texto y corre el tiempo pedido (de serie 10 s).
 * Deja capturas en /tmp/c64_0.ppm (arranque), c64_1.ppm (tras teclear), c64_2.ppm (al final) y el sonido del SID en
 * /tmp/c64.wav (44100 Hz mono). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "c64.h"
static unsigned char rb[8192], rk[8192], rc[4096], fb[C64_W * C64_H];
static const unsigned pal[16] = { 0x000000,0xFFFFFF,0x883932,0x67B6BD,0x8B3F96,0x55A049,0x40318D,0xBFCE72,
                                  0x8B5429,0x574200,0xB86962,0x505050,0x787878,0x94E089,0x7869C4,0x9F9F9F };
static struct c64 C;
static FILE *wav;
static long nwav;

static void rd(const char *n, unsigned char *b, int sz)
{
    FILE *f = fopen(n, "rb");
    if (!f || fread(b, 1, sz, f) != (size_t)sz) { fprintf(stderr, "falta %s\n", n); exit(1); }
    fclose(f);
}
static void dump(int k)
{
    char n[64];
    FILE *f;
    snprintf(n, sizeof n, "/tmp/c64_%d.ppm", k);
    f = fopen(n, "wb");
    fprintf(f, "P6 %d %d 255\n", C64_W, C64_H);
    for (int i = 0; i < C64_W * C64_H; i++) { unsigned v = pal[fb[i] & 15]; fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f); }
    fclose(f);
}
static void cuadro(void)
{
    short s[882];
    c64_frame(&C);
    c64_sid_render(&C, s, 882);
    fwrite(s, 2, 882, wav);
    nwav += 882;
}
static void type(const char *s)
{
    for (; *s; s++) {
        int col, row, sh;
        if (!c64_key_ascii(*s, &col, &row, &sh)) continue;
        if (sh) c64_key(&C, 1, 7, 1);
        c64_key(&C, col, row, 1);
        for (int i = 0; i < 3; i++) cuadro();
        c64_key(&C, col, row, 0);
        if (sh) c64_key(&C, 1, 7, 0);
        for (int i = 0; i < 3; i++) cuadro();
    }
}
static void w32(unsigned v) { fputc(v, wav); fputc(v >> 8, wav); fputc(v >> 16, wav); fputc(v >> 24, wav); }
int main(int argc, char **argv)
{
    double segs = argc > 3 ? atof(argv[3]) : 10;
    int l = argc > 1 ? (int)strlen(argv[1]) : 0;
    rd("roms/BASIC.ROM", rb, 8192); rd("roms/KERNAL.ROM", rk, 8192); rd("roms/CHARGEN.ROM", rc, 4096);
    wav = fopen("/tmp/c64.wav", "wb");
    fseek(wav, 44, SEEK_SET);
    c64_init(&C, rb, rk, rc, fb);
    if (l > 4 && (!strcmp(argv[1] + l - 4, ".SID") || !strcmp(argv[1] + l - 4, ".sid"))) {
        static unsigned char d[70000];
        struct c64psid P;
        FILE *f = fopen(argv[1], "rb");
        int n = (int)fread(d, 1, sizeof d, f);
        fclose(f);
        if (c64_psid_open(d, n, &P)) { printf("no es un .SID\n"); return 1; }
        c64_psid_cancion(&C, &P, argc > 2 ? atoi(argv[2]) : 0);
        printf("%s \"%s\" de %s (%s)  cargado en $%04X, init $%04X, play $%04X, cancion %d/%d, %s\n",
               P.rsid ? "RSID" : "PSID", P.nombre, P.autor, P.publicado, P.carga, P.init, P.play, P.cancion,
               P.canciones, P.cia ? "CIA" : "50 Hz");
        for (int i = 0; i < (int)(segs * 50); i++) {
            short s[882];
            c64_psid_cuadro(&C, &P);
            c64_sid_render(&C, s, 882);
            fwrite(s, 2, 882, wav);
            nwav += 882;
        }
        if (P.cia) printf("la CIA1 quedo a %u ciclos = %.1f llamadas por segundo\n", C.cia1.la + 1, 985248.0 / (C.cia1.la + 1));
        goto fin;
    }
    for (int i = 0; i < 150; i++) cuadro();
    dump(0);
    if (argc > 1 && argv[1][0]) {
        static unsigned char p[65538];
        FILE *f = fopen(argv[1], "rb");
        int n = (int)fread(p, 1, sizeof p, f);
        fclose(f);
        printf("PRG en %04X\n", c64_load_prg(&C, p, n));
    }
    if (argc > 2) type(argv[2]);
    dump(1);
    for (int i = 0; i < (int)(segs * 50); i++) cuadro();
    dump(2);
fin:
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); w32(36 + nwav * 2); fwrite("WAVEfmt ", 1, 8, wav);
    w32(16); fputc(1, wav); fputc(0, wav); fputc(1, wav); fputc(0, wav); w32(44100); w32(88200);
    fputc(2, wav); fputc(0, wav); fputc(16, wav); fputc(0, wav); fwrite("data", 1, 4, wav); w32(nwav * 2);
    fclose(wav);
    printf("PC=%04X cuadros=%d jam=%d  sonido: /tmp/c64.wav (%.1f s)\n", C.pc, C.frame, C.jammed, nwav / 44100.0);
    return 0;
}
