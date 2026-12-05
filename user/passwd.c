/* passwd - cambia la clave de sudo (hay que ser root: sudo passwd).
 * El kernel la guarda HASHEADA con una sal nueva en HD0.1:/ETC/SUDO.PW: el archivo ya no lleva la clave. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <sys/syscall.h>
static void get(const char *msg, char *b, int n)
{
    struct termios o, r;
    fputs(msg, stdout); fflush(stdout);
    tcgetattr(0, &o); r = o; r.c_lflag &= ~ECHO; tcsetattr(0, TCSANOW, &r);
    if (!fgets(b, n, stdin)) b[0] = 0;
    tcsetattr(0, TCSANOW, &o);
    b[strcspn(b, "\r\n")] = 0;
    puts("");
}
int main(void)
{
    char a[64], b[64];
    if (getuid()) { puts("passwd: hay que ser root (usa: sudo passwd)"); return 1; }
    get("Nueva contrasena: ", a, sizeof a);
    get("Repitela: ", b, sizeof b);
    if (strcmp(a, b)) { puts("passwd: no coinciden; no se cambio nada"); return 1; }
    if (!a[0]) { puts("passwd: vacia no"); return 1; }
    if (syscall(403, a)) { puts("passwd: no pude guardarla"); return 1; }
    puts("passwd: contrasena cambiada (se guarda hasheada con sal en HD0.1:/ETC/SUDO.PW)");
    return 0;
}
