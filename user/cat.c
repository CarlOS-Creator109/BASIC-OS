#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
/* cat [ARCHIVO...]: sin archivos lee la entrada (teclado o un tubo) */
static int copy(int fd)
{
    char b[512];
    long n;
    while ((n = read(fd, b, sizeof b)) > 0) write(1, b, (size_t)n);
    return 0;
}
int main(int argc, char **argv)
{
    int i;
    if (argc < 2) return copy(0);
    for (i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        if (fd < 0) { fprintf(stderr, "cat: no se pudo abrir %s\n", argv[i]); return 1; }
        copy(fd);
        close(fd);
    }
    return 0;
}
