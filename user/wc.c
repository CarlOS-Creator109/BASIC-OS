#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
/* wc: lineas, palabras y bytes de la entrada (o de un archivo) */
int main(int argc, char **argv)
{
    char b[512];
    long n, l = 0, w = 0, c = 0, i;
    int fd = argc > 1 ? open(argv[1], O_RDONLY) : 0, in = 0;
    if (fd < 0) { fprintf(stderr, "wc: no se pudo abrir %s\n", argv[1]); return 1; }
    while ((n = read(fd, b, sizeof b)) > 0)
        for (i = 0; i < n; i++, c++) {
            if (b[i] == '\n') l++;
            if (b[i] == ' ' || b[i] == '\n' || b[i] == '\t') in = 0;
            else if (!in) { in = 1; w++; }
        }
    printf("%7ld %7ld %7ld\n", l, w, c);
    return 0;
}
