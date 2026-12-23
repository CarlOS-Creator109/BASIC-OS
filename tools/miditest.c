/* miditest.c - prueba en Linux el sintetizador de MIDI.APP: gcc -O2 -I sys tools/miditest.c -o miditest
 *              ./miditest ARCHIVO.MID SALIDA.WAV */
#include <stdio.h>
#include <stdlib.h>
#include "midisyn.h"
static struct midisyn m;
int main(int argc, char **argv)
{
    static unsigned char dat[4 << 20];
    static short buf[2 * 4096];
    FILE *f, *o;
    long n, frames = 0;
    unsigned hdr[11];
    int pico = 0, k;
    if (argc < 3 || !(f = fopen(argv[1], "rb"))) return 1;
    n = (long)fread(dat, 1, sizeof dat, f);
    fclose(f);
    if (ms_abre(&m, dat, (ms_u32)n)) { printf("no es MIDI\n"); return 1; }
    printf("titulo '%s', %d pistas, division %d, dura %.1f s\n", m.titulo, m.npistas, m.division, m.total / (double)MS_RATE);
    o = fopen(argv[2], "wb");
    fwrite(hdr, 1, 44, o);
    for (;;) {
        int r = ms_render(&m, buf, 4096);
        for (k = 0; k < r * 2; k++) if (abs(buf[k]) > pico) pico = abs(buf[k]);
        fwrite(buf, 4, (size_t)r, o);
        frames += r;
        if (r < 4096) break;
    }
    {   unsigned char h[44] = "RIFF....WAVEfmt ";
        unsigned d = (unsigned)frames * 4;
        *(unsigned *)(h + 4) = 36 + d; *(unsigned *)(h + 16) = 16; *(unsigned short *)(h + 20) = 1;
        *(unsigned short *)(h + 22) = 2; *(unsigned *)(h + 24) = MS_RATE; *(unsigned *)(h + 28) = MS_RATE * 4;
        *(unsigned short *)(h + 32) = 4; *(unsigned short *)(h + 34) = 16;
        h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a'; *(unsigned *)(h + 40) = d;
        fseek(o, 0, SEEK_SET); fwrite(h, 1, 44, o); }
    fclose(o);
    printf("%ld cuadros (%.1f s), pico %d\n", frames, frames / (double)MS_RATE, pico);
    return 0;
}
