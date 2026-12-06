/* sh - la shell de ring 3 de BASIC-OS
 *   HOLA uno dos          corre HD0.1:/BIN/HOLA.ELF con argumentos
 *   TIC 5 300 &           en segundo plano
 *   ECHO hola | MAY | WC  tubos (hasta 6 programas)
 *   CAT X.TXT > Y.TXT     redireccion: > (crea), >> (agrega), < (entrada)
 *   PS, KILL n, CD, EXIT  (ESC mata todo; Ctrl+C solo el programa en primer plano)
 *   LS, GREP, SED, AWK... si no hay /BIN/X.ELF se corre el comando de busybox (BUSYBOX.ELF)
 * Se lanza con RUN3 "HD0.1:/BIN/SH.ELF" o desde ARCHIVOS. */
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>

#define MAXC 6
static char dir[64] = "HD0.1:";

static void up(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

static void fullpath(char *o, const char *n, int max)
{
    if (strchr(n, ':')) snprintf(o, max, "%s", n);
    else if (n[0] == '/') snprintf(o, max, "%s%s", dir, n);
    else snprintf(o, max, "%s%s%s", dir, dir[strlen(dir) - 1] == ':' ? "/" : "/", n);
}

struct cmd { char *v[16]; int n; char *in, *out; int app; };

/* parte la linea en comandos separados por |, con < > >> y & */
static int parse(char *s, struct cmd *c, int *bg)
{
    int nc = 1;
    memset(c, 0, sizeof(struct cmd) * MAXC);
    *bg = 0;
    for (;;) {
        char *t;
        while (*s == ' ' || *s == '\n') *s++ = 0;
        if (!*s) break;
        if (*s == '|') { *s++ = 0; if (nc == MAXC) return -1; nc++; continue; }
        if (*s == '&') { *s++ = 0; *bg = 1; continue; }
        if (*s == '<' || *s == '>') {
            int out = *s == '>', app = s[1] == '>';
            *s++ = 0; if (app) *s++ = 0;
            while (*s == ' ') *s++ = 0;
            t = s;
            while (*s && *s != ' ' && *s != '\n' && *s != '|' && *s != '<' && *s != '>' && *s != '&') s++;
            if (*s) { char ch = *s; *s = 0; if (ch == '|' || ch == '<' || ch == '>' || ch == '&') *s = ch; else s++; }
            if (out) { c[nc - 1].out = t; c[nc - 1].app = app; } else c[nc - 1].in = t;
            continue;
        }
        t = s;
        while (*s && *s != ' ' && *s != '\n' && *s != '|' && *s != '<' && *s != '>' && *s != '&') s++;
        if (c[nc - 1].n < 15) c[nc - 1].v[c[nc - 1].n++] = t;
        if (*s == ' ' || *s == '\n') *s++ = 0;
        else if (*s) { char ch = *s; *s = 0; memmove(s + 1, s, strlen(s + 1) + 1); s[1] = ch; s++; }
    }
    return nc;
}

/* npa_line vivia en ulibc, que ya no entra en la compilacion. Es el syscall propio 400:
 * deja en 'o' la linea i de la tabla de procesos. OJO: el kernel escribe hasta 96 bytes. */
static int npa_line(int i, char *o) { return (int)syscall(400, (long)i, (long)o); }

int main(void)
{
    char l[256];
    struct cmd c[MAXC];
    printf("SH de BASIC-OS (ring 3, NPA %d). | < > >> &, PS, KILL n, CD, EXIT. Ctrl+C corta, ESC mata todo.\n", getpid());
    for (;;) {
        int nc, bg, i, st, npa, pids[MAXC], prev = -1;
        while ((npa = waitpid(-1, &st, WNOHANG)) > 0)
            printf("[%d] termino (%s %d)\n", npa, WIFEXITED(st) ? "codigo" : "senal", WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
        printf("%s$ ", dir);
        if (!fgets(l, sizeof l, stdin)) break;
        nc = parse(l, c, &bg);
        if (nc < 0) { printf("sh: maximo %d programas por tubo\n", MAXC); continue; }
        if (!c[0].n) continue;
        up(c[0].v[0]);
        if (!strcmp(c[0].v[0], "EXIT")) break;
        if (!strcmp(c[0].v[0], "PS")) {
            char ln[96];
            for (i = 0; npa_line(i, ln); i++) printf("%s\n", ln);
            continue;
        }
        if (!strcmp(c[0].v[0], "KILL")) {
            if (c[0].n < 2 || kill(atoi(c[0].v[1]), SIGTERM) < 0) printf("kill: no existe ese NPA\n");
            continue;
        }
        if (!strcmp(c[0].v[0], "CD")) {
            if (c[0].n < 2) snprintf(dir, sizeof dir, "HD0.1:");
            else { char t[64]; fullpath(t, c[0].v[1], sizeof t); up(t); snprintf(dir, sizeof dir, "%s", t); }
            continue;
        }
        for (i = 0; i < nc; i++) {
            int pf[2] = { -1, -1 };
            if (!c[i].n) { printf("sh: falta un programa junto a |\n"); break; }
            if (i < nc - 1 && pipe(pf) < 0) { printf("sh: no hay tubos libres\n"); break; }
            npa = fork();
            if (npa < 0) { printf("sh: no hay memoria para otro proceso\n"); if (pf[0] >= 0) { close(pf[0]); close(pf[1]); } break; }
            if (npa == 0) {
                char path[80], f[80];
                if (prev >= 0) { dup2(prev, 0); close(prev); }
                if (pf[1] >= 0) { dup2(pf[1], 1); close(pf[1]); close(pf[0]); }
                if (c[i].in) {
                    int fd; fullpath(f, c[i].in, sizeof f);
                    if ((fd = open(f, O_RDONLY)) < 0) { fprintf(stderr, "sh: no existe %s\n", f); exit(1); }
                    dup2(fd, 0); close(fd);
                }
                if (c[i].out) {
                    int fd; fullpath(f, c[i].out, sizeof f);
                    if ((fd = open(f, O_WRONLY | O_CREAT | (c[i].app ? O_APPEND : O_TRUNC))) < 0) { fprintf(stderr, "sh: no puedo escribir %s\n", f); exit(1); }
                    dup2(fd, 1); close(fd);
                }
                up(c[i].v[0]);
                if (strchr(c[i].v[0], ':')) snprintf(path, sizeof path, "%s", c[i].v[0]);
                else snprintf(path, sizeof path, "HD0.1:/BIN/%s.ELF", c[i].v[0]);
                c[i].v[c[i].n] = 0;
                execv(path, c[i].v);
                if (!strchr(c[i].v[0], ':'))            /* no hay /BIN/X.ELF: quiza es un comando de busybox (ls, grep...) */
                    execv("HD0.1:/BIN/BUSYBOX.ELF", c[i].v);
                fprintf(stderr, "sh: %s: no existe (ni en /BIN ni en busybox)\n", c[i].v[0]);
                exit(127);
            }
            pids[i] = npa;
            if (prev >= 0) close(prev);
            if (pf[1] >= 0) close(pf[1]);
            prev = pf[0];
        }
        if (prev >= 0) close(prev);
        if (bg) { printf("[%d] en segundo plano\n", npa); continue; }
        while (--i >= 0)
            if (waitpid(pids[i], &st, 0) > 0 && st && i == nc - 1) {
                if (WIFEXITED(st)) printf("[NPA %d termino con codigo %d]\n", pids[i], WEXITSTATUS(st));
                else printf("[NPA %d termino por la senal %d]\n", pids[i], WTERMSIG(st));
            }
    }
    printf("chao\n");
    return 0;
}
