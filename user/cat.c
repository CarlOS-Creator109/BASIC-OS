#include <stdio.h>
/* cat ARCHIVO...: lee con open/read y escribe a la consola */
int main(int argc, char **argv)
{
    char b[512];
    int i;
    for (i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        long n;
        if (fd < 0) { printf("cat: no se pudo abrir %s\n", argv[i]); return 1; }
        while ((n = read(fd, b, sizeof b)) > 0) write(1, b, (size_t)n);
        close(fd);
    }
    return 0;
}
