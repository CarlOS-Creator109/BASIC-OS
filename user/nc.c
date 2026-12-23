/* nc.c - netcat de BASIC-OS: una conexion TCP que se queda abierta (0007).
 *   RUN3 "/BIN/NC.ELF","HOST PUERTO"          lo que escribes va al servidor y lo que manda sale en pantalla
 *                                             (sirve para un chat, IRC a mano, telnet sencillo, SMTP...)
 *   RUN3 "/BIN/NC.ELF","-T HOST PUERTO"       prueba contra un servidor de eco que saluda primero:
 *                                             saludo, tres idas y vueltas, y un aviso que manda el solo
 * Para salir: Ctrl+D en una linea vacia, o que el servidor cierre. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <poll.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int conecta(const char *host, const char *puerto)
{
    struct addrinfo pista, *r = 0;
    int s;
    memset(&pista, 0, sizeof pista);
    pista.ai_family = AF_INET;
    pista.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, puerto, &pista, &r) || !r) { fprintf(stderr, "nc: no encuentro %s\n", host); return -1; }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0 || connect(s, r->ai_addr, r->ai_addrlen) < 0) {
        perror("nc: no se pudo conectar");
        freeaddrinfo(r);
        return -1;
    }
    freeaddrinfo(r);
    return s;
}

/* esperar hasta ms a que llegue algo y juntarlo en b (hasta encontrar fin, si se da) */
static int espera(int s, char *b, int cap, int ms, const char *fin)
{
    int n = 0;
    struct pollfd p = { s, POLLIN, 0 };
    b[0] = 0;
    while (n < cap - 1 && poll(&p, 1, ms) > 0) {
        int r = read(s, b + n, cap - 1 - n);
        if (r <= 0) break;
        n += r; b[n] = 0;
        if (fin && strstr(b, fin)) break;
    }
    return n;
}

static int ok(const char *que, int bien)
{
    printf("%-36s %s\n", que, bien ? "BIEN" : "MAL");
    return bien;
}

static int prueba(const char *host, const char *puerto)
{
    char b[512], m[64];
    int s = conecta(host, puerto), i, bien = 1;
    struct pollfd p;
    if (s < 0) return 1;
    bien &= ok("saludo del servidor (sin mandar nada)", espera(s, b, sizeof b, 3000, "\n") > 0 && strstr(b, "HOLA"));
    for (i = 1; i <= 3; i++) {
        int l = sprintf(m, "mensaje %d\n", i);
        write(s, m, l);
        espera(s, b, sizeof b, 3000, "\n");
        bien &= ok(i == 1 ? "eco 1" : i == 2 ? "eco 2" : "eco 3", !strncmp(b, m, l));
    }
    p.fd = s; p.events = POLLIN;
    bien &= ok("poll sin datos devuelve 0", poll(&p, 1, 0) == 0);
    write(s, "AVISA\n", 6);                         /* el servidor contesta "OK" y, 1 s despues, "AVISO" */
    espera(s, b, sizeof b, 3000, "OK\n");
    bien &= ok("poll despierta con el aviso", espera(s, b, sizeof b, 4000, "AVISO") > 0 && strstr(b, "AVISO"));
    write(s, "ADIOS\n", 6);                         /* el servidor cierra: read da 0 */
    espera(s, b, sizeof b, 3000, 0);
    bien &= ok("el servidor cierra: read da 0", read(s, b, sizeof b) == 0);
    close(s);
    printf(bien ? "TODO BIEN\n" : "ALGO FALLO\n");
    return !bien;
}

int main(int argc, char **argv)
{
    char b[2048];
    struct pollfd p[2];
    int s;
    if (argc == 4 && (!strcmp(argv[1], "-T") || !strcmp(argv[1], "-t"))) return prueba(argv[2], argv[3]);
    if (argc != 3) { fprintf(stderr, "uso: nc HOST PUERTO   (o nc -T HOST PUERTO para la prueba)\n"); return 2; }
    if ((s = conecta(argv[1], argv[2])) < 0) return 1;
    printf("conectado a %s:%s (Ctrl+D para salir)\n", argv[1], argv[2]);
    fflush(stdout);
    p[0].fd = 0; p[0].events = POLLIN;
    p[1].fd = s; p[1].events = POLLIN;
    for (;;) {
        int n;
        if (poll(p, 2, -1) < 0) break;
        if (p[1].revents) {
            n = read(s, b, sizeof b);
            if (n <= 0) { printf("\n[el servidor cerro la conexion]\n"); break; }
            fwrite(b, 1, n, stdout);
            fflush(stdout);
        }
        if (p[0].revents) {
            n = read(0, b, sizeof b);
            if (n <= 0) break;
            if (write(s, b, n) < 0) { printf("[no se pudo mandar: la conexion se cerro]\n"); break; }
        }
    }
    close(s);
    return 0;
}
