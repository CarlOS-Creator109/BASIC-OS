/* prueba en Linux: cc -O2 c64.c c64test.c -o /tmp/c64test && /tmp/c64test [PRG] ["texto"] -> /tmp/c64_N.ppm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "c64.h"
static unsigned char rb[8192], rk[8192], rc[4096], fb[C64_W * C64_H];
static const unsigned pal[16] = { 0x000000,0xFFFFFF,0x883932,0x67B6BD,0x8B3F96,0x55A049,0x40318D,0xBFCE72,
                                  0x8B5429,0x574200,0xB86962,0x505050,0x787878,0x94E089,0x7869C4,0x9F9F9F };
static void rd(const char *n, unsigned char *b, int sz) { FILE *f = fopen(n, "rb"); fread(b, 1, sz, f); fclose(f); }
static void dump(int k) { char n[64]; FILE *f; snprintf(n, 64, "/tmp/c64_%d.ppm", k); f = fopen(n, "wb");
    fprintf(f, "P6 %d %d 255\n", C64_W, C64_H);
    for (int i = 0; i < C64_W * C64_H; i++) { unsigned v = pal[fb[i] & 15]; fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f); }
    fclose(f); }
static struct c64 C;
static void type(const char *s) {
    for (; *s; s++) { int col, row, sh;
        if (!c64_key_ascii(*s, &col, &row, &sh)) continue;
        if (sh) c64_key(&C, 1, 7, 1);
        c64_key(&C, col, row, 1); for (int i = 0; i < 3; i++) c64_frame(&C);
        c64_key(&C, col, row, 0); if (sh) c64_key(&C, 1, 7, 0); for (int i = 0; i < 3; i++) c64_frame(&C); }
}
int main(int argc, char **argv) {
    rd("roms/BASIC.ROM", rb, 8192); rd("roms/KERNAL.ROM", rk, 8192); rd("roms/CHARGEN.ROM", rc, 4096);
    c64_init(&C, rb, rk, rc, fb);
    for (int i = 0; i < 150; i++) c64_frame(&C);
    dump(0);
    if (argc > 1 && argv[1][0]) { static unsigned char p[65536]; FILE *f = fopen(argv[1], "rb"); int n = fread(p, 1, sizeof p, f); fclose(f);
        printf("PRG en %04X\n", c64_load_prg(&C, p, n)); }
    if (argc > 2) type(argv[2]);
    for (int i = 0; i < 100; i++) c64_frame(&C);
    dump(1);
    for (int i = 0; i < 250; i++) c64_frame(&C);
    dump(2);
    printf("PC=%04X frames=%d jam=%d\n", C.pc, C.frame, C.jammed);
    printf("VIC:"); for (int i = 0; i < 0x2F; i++) printf(" %02X", C.vic[i]); printf("\nptr %d %d  data %02X %02X\n", C.ram[2040], C.ram[2041], C.ram[832], C.ram[900]);
    return 0;
}
