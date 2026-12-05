/* sudo - "Super Usuario Destinado Orientado": como en Linux, corre un comando como root (uid 0) despues de pedir
 * la clave (la de fabrica es "bos"; se cambia con  sudo passwd).
 *   sudo comando args      el comando como root (los de /BIN o los de busybox)
 *   sudo -s                una shell de root (busybox ash, prompt #)
 *   sudo                   sin nada: un BASIC de root en ring 3 (lo que hace el comando SUDO de BASIC) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <errno.h>

/* El kernel (syscall 401) guarda la clave hasheada con una sal y lleva su PROPIO contador de fallos: a partir
 * del tercero seguido no vuelve a mirar la clave hasta que pase el castigo, y contesta EAGAIN. Estos 3 intentos
 * de aqui son solo para que el aviso se vea bien: el limite de verdad ya no depende de este programa. */
static int ask(void)
{
    struct termios o, r;
    char pw[64];
    int t, n;
    for (t = 0; t < 3; t++) {
        fputs("[sudo] contrasena para bos: ", stdout);
        fflush(stdout);
        tcgetattr(0, &o);
        r = o;
        r.c_lflag &= ~ECHO;                     /* la clave no se ve */
        tcsetattr(0, TCSANOW, &r);
        if (!fgets(pw, sizeof pw, stdin)) pw[0] = 0;
        tcsetattr(0, TCSANOW, &o);
        fputs("\n", stdout);
        n = (int)strlen(pw);
        while (n && (pw[n - 1] == '\n' || pw[n - 1] == '\r')) pw[--n] = 0;
        errno = 0;
        if (syscall(401, pw) == 0) return 0;
        if (errno == EAGAIN) {                  /* el kernel esta castigando: no sirve seguir probando */
            puts("sudo: demasiados intentos seguidos; espera unos segundos.");
            return 1;
        }
        if (t < 2) puts("Lo siento, intentalo otra vez.");
    }
    puts("sudo: 3 intentos de contrasena incorrectos");
    return 1;
}

int main(int argc, char **argv)
{
    static char path[128];
    struct stat st;
    char *bb[3] = { "sh", 0, 0 };
    if (getuid() != 0) {
        static int first = 1;
        if (first && access("/HOME/BOS/SUDO.OK", F_OK)) {
            puts("\nConfiamos en que has recibido la charla habitual del administrador del sistema.");
            puts("Generalmente se resume en estas tres cosas:\n");
            puts("    #1) Respeta la privacidad de los demas.");
            puts("    #2) Piensa antes de teclear.");
            puts("    #3) Un gran poder conlleva una gran responsabilidad.\n");
            puts("    #4) El Departamento de QA no se mueve: si rompes algo, es tuyo.\n");
            first = 0;
        }
        if (ask()) return 1;
        { FILE *f = fopen("/HOME/BOS/SUDO.OK", "w"); if (f) fclose(f); }
    }
    if (argc < 2) {                             /* sin comando: el BASIC de root */
        char *av[] = { "/BIN/BASIC3.ELF", 0 };
        execv(av[0], av);
        perror("sudo: BASIC3");
        return 1;
    }
    if (!strcmp(argv[1], "-s")) { execv("/BIN/BUSYBOX.ELF", bb); perror("sudo: sh"); return 1; }
    if (strchr(argv[1], '/') || strchr(argv[1], ':')) snprintf(path, sizeof path, "%s", argv[1]);
    else {
        int i;
        snprintf(path, sizeof path, "/BIN/%s.ELF", argv[1]);
        for (i = 5; path[i]; i++) if (path[i] >= 'a' && path[i] <= 'z') path[i] -= 32;
        if (stat(path, &st)) snprintf(path, sizeof path, "/BIN/BUSYBOX.ELF");    /* ls, rm, cp...: de busybox */
    }
    execv(path, argv + 1);
    fprintf(stderr, "sudo: %s: no existe\n", argv[1]);
    return 1;
}
