/* sh - la shell de ring 3 de BASIC-OS: lee una linea, hace fork + execv del programa de /BIN y espera (wait).
 *   HOLA uno dos      corre HD0.1:/BIN/HOLA.ELF con argumentos
 *   SPIN &            en segundo plano (no se espera)
 *   PS                tabla de procesos (NPA)
 *   KILL n            termina el NPA n
 *   EXIT              sale de la shell (ESC mata a todos)
 * Se lanza con RUN3 "HD0.1:/BIN/SH.ELF" o desde ARCHIVOS. */
#include <stdio.h>

static int split(char *s, char **v, int max)
{
    int n = 0;
    while (*s && n < max - 1) {
        while (*s == ' ' || *s == '\n') *s++ = 0;
        if (!*s) break;
        v[n++] = s;
        while (*s && *s != ' ' && *s != '\n') s++;
    }
    v[n] = 0;
    return n;
}

static void up(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

int main(void)
{
    char l[200], path[80], *v[16];
    printf("SH de BASIC-OS (ring 3, NPA %d). Programas de HD0.1:/BIN. PS, KILL n, EXIT; ESC mata todo.\n", getpid());
    for (;;) {
        int n, bg, npa, st;
        while ((npa = waitpid(-1, &st, WNOHANG)) > 0)        /* los de segundo plano que ya terminaron */
            printf("[%d] termino (%s %d)\n", npa, WIFEXITED(st) ? "codigo" : "senal", WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
        printf("NPA%d$ ", getpid());
        if (!fgets(l, sizeof l, stdin)) break;
        n = split(l, v, 16);
        if (!n) continue;
        up(v[0]);
        bg = n > 1 && !strcmp(v[n - 1], "&");
        if (bg) v[--n] = 0;
        if (!strcmp(v[0], "EXIT")) break;
        if (!strcmp(v[0], "PS")) {
            char ln[96];
            int i;
            for (i = 0; npa_line(i, ln); i++) printf("%s\n", ln);
            continue;
        }
        if (!strcmp(v[0], "KILL")) {
            if (n < 2 || kill(atoi(v[1]), SIGTERM) < 0) printf("kill: no existe ese NPA\n");
            continue;
        }
        if (strchr(v[0], ':')) snprintf(path, sizeof path, "%s", v[0]);
        else snprintf(path, sizeof path, "HD0.1:/BIN/%s.ELF", v[0]);
        npa = fork();
        if (npa < 0) { printf("sh: no hay memoria para otro proceso\n"); continue; }
        if (npa == 0) {
            execv(path, v);
            printf("sh: %s: no existe (busque %s)\n", v[0], path);
            exit(127);
        }
        if (bg) { printf("[%d] en segundo plano\n", npa); continue; }
        if (waitpid(npa, &st, 0) > 0 && st) {
            if (WIFEXITED(st)) printf("[NPA %d termino con codigo %d]\n", npa, WEXITSTATUS(st));
            else printf("[NPA %d termino por la senal %d]\n", npa, WTERMSIG(st));
        }
    }
    printf("chao\n");
    return 0;
}
