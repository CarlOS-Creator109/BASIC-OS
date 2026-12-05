/* pkg - la tienda (hub) desde ring 3. Leer es libre; instalar o borrar cambia /BIN o /APPS: hace falta sudo.
 *   pkg list                  el catalogo del hub
 *   sudo pkg install NOMBRE   lo baja: un ELF va a /BIN/NOMBRE.ELF (se corre por nombre), un .BIN de la tienda
 *                             a /APPS (sale en el escritorio), un .BAS a /HOME/BOS
 *   sudo pkg remove NOMBRE
 * El hub es el de HD0.1:/HUB.CFG (primera linea) o https://basic-os.onrender.com */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/syscall.h>
#include <sys/stat.h>

static char hub[200] = "https://basic-os.onrender.com";

static long get(const char *url, char *buf, long cap, int *status)
{
    return syscall(402, url, buf, cap, status);
}

static void up(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

int main(int argc, char **argv)
{
    long cap = 8 << 20;                         /* paquetes del hub: hasta 8 MB (los .BIN son de 2 MB) */
    char *buf = malloc((size_t)cap);
    char url[300], dst[128], name[64];
    int st = 0;
    long n;
    if (!buf) { puts("pkg: sin memoria"); return 1; }
    FILE *f = fopen("/HUB.CFG", "r");
    if (f) { if (fgets(hub, sizeof hub, f)) hub[strcspn(hub, "\r\n ")] = 0; fclose(f); }
    if (argc < 2 || (!strcmp(argv[1], "install") && argc < 3) || (!strcmp(argv[1], "remove") && argc < 3)) {
        puts("uso: pkg list | sudo pkg install NOMBRE | sudo pkg remove NOMBRE");
        return 1;
    }
    if (!strcmp(argv[1], "list")) {
        snprintf(url, sizeof url, "%s/list", hub);
        printf("pkg: %s ...\n", url);
        n = get(url, buf, cap - 1, &st);
        if (n < 0) { printf("pkg: sin red (%ld). En QEMU: -nic user,model=e1000\n", n); return 1; }
        buf[n] = 0;
        fputs(buf, stdout);
        return 0;
    }
    snprintf(name, sizeof name, "%s", argv[2]);
    up(name);
    if (!strchr(name, '.')) strcat(name, ".BIN");
    if (!strcmp(argv[1], "remove")) {
        const char *where[] = { "/BIN/%.*s.ELF", "/APPS/%s", "/HOME/BOS/%s", 0 };
        int i, ok = 0;
        for (i = 0; where[i]; i++) {
            if (i == 0) snprintf(dst, sizeof dst, where[0], (int)(strchr(name, '.') - name), name);
            else snprintf(dst, sizeof dst, where[i], name);
            if (!unlink(dst)) { printf("pkg: borrado %s\n", dst); ok = 1; }
            else if (errno == EACCES) { puts("pkg: permiso denegado. Usa: sudo pkg remove NOMBRE"); return 1; }
        }
        if (!ok) printf("pkg: %s no esta instalado\n", name);
        return !ok;
    }
    if (strcmp(argv[1], "install")) { puts("pkg: no conozco esa orden"); return 1; }
    if (getuid() != 0) { puts("pkg: instalar cambia el sistema: necesitas sudo (sudo pkg install NOMBRE)"); return 1; }
    snprintf(url, sizeof url, "%s/get/%s", hub, name);
    printf("pkg: bajando %s ...\n", url);
    n = get(url, buf, cap, &st);
    if (n < 0) { printf("pkg: sin red (%ld)\n", n); return 1; }
    if (st != 200) { printf("pkg: el hub respondio %d (no existe?)\n", st); return 1; }
    if (n > 4 && !memcmp(buf, "\x7f" "ELF", 4))
        snprintf(dst, sizeof dst, "/BIN/%.*s.ELF", (int)(strchr(name, '.') - name), name);
    else if (n > 4 && !memcmp(buf, "PCBM", 4)) { mkdir("/APPS", 0755); snprintf(dst, sizeof dst, "/APPS/%s", name); }
    else snprintf(dst, sizeof dst, "/HOME/BOS/%s", name);
    f = fopen(dst, "w");
    if (!f) { printf("pkg: no pude escribir %s\n", dst); return 1; }
    fwrite(buf, 1, (size_t)n, f);
    if (fclose(f)) { printf("pkg: fallo al guardar %s\n", dst); return 1; }
    printf("pkg: instalado %s (%ld bytes)\n", dst, n);
    return 0;
}
