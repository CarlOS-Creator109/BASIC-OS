/* sockt.c - prueba de sockets de ring 3: socketpair, AF_UNIX con fork, DNS (getaddrinfo) y TCP por BN.
 *   RUN3 "HD0.1:/BIN/SOCKT.ELF"                  las tres primeras
 *   RUN3 "HD0.1:/BIN/SOCKT.ELF 10.0.2.2 8080 /"  y ademas un GET por TCP a esa IP, puerto y ruta */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int ok(const char *que, int bien)
{
    printf("%-34s %s\n", que, bien ? "BIEN" : "MAL");
    return bien;
}

int main(int argc, char **argv)
{
    int sv[2], s, c, n;
    char b[256];
    struct sockaddr_un a;

    /* 1. socketpair: lo que entra por un lado sale por el otro, y al reves */
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0) {
        write(sv[0], "ping", 4);
        n = read(sv[1], b, sizeof b);
        write(sv[1], "pong", 4);
        n += read(sv[0], b + 4, sizeof b - 4);
        ok("socketpair ida y vuelta", n == 8 && !memcmp(b, "pingpong", 8));
        close(sv[0]); close(sv[1]);
    } else ok("socketpair", 0);

    /* 2. AF_UNIX con nombre: el hijo se conecta y escribe, el padre acepta y lee */
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path + 1, "bos-prueba");          /* nombre abstracto */
    s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s >= 0 && bind(s, (struct sockaddr *)&a, sizeof(sa_family_t) + 11) == 0 && listen(s, 4) == 0) {
        pid_t p = fork();
        if (p == 0) {
            int k = socket(AF_UNIX, SOCK_STREAM, 0);
            if (connect(k, (struct sockaddr *)&a, sizeof(sa_family_t) + 11) == 0) {
                write(k, "hola desde el hijo", 18);
                n = read(k, b, sizeof b);
                _exit(n == 2 && !memcmp(b, "ok", 2) ? 0 : 3);
            }
            _exit(2);
        }
        c = accept(s, 0, 0);
        n = c >= 0 ? read(c, b, sizeof b) : -1;
        if (c >= 0) write(c, "ok", 2);
        {   int st = 0; waitpid(p, &st, 0);
            ok("AF_UNIX bind/listen/accept/connect", n == 18 && !memcmp(b, "hola desde el hijo", 18) && WEXITSTATUS(st) == 0); }
        if (c >= 0) close(c);
        close(s);
    } else ok("AF_UNIX bind/listen", 0);

    /* 3. DNS: getaddrinfo pregunta por UDP al puerto 53 y el kernel lo resuelve con BN */
    {
        struct addrinfo h, *r = 0;
        memset(&h, 0, sizeof h);
        h.ai_family = AF_INET;
        h.ai_socktype = SOCK_STREAM;
        n = getaddrinfo("example.com", "80", &h, &r);
        if (n == 0 && r) {
            char ip[32];
            inet_ntop(AF_INET, &((struct sockaddr_in *)r->ai_addr)->sin_addr, ip, sizeof ip);
            printf("   example.com -> %s\n", ip);
            freeaddrinfo(r);
        } else printf("   getaddrinfo: %s\n", gai_strerror(n));
        ok("DNS (getaddrinfo)", n == 0);
    }

    /* 4. TCP por BN: pregunta-respuesta */
    if (argc >= 4) {
        struct sockaddr_in t;
        long tot = 0;
        memset(&t, 0, sizeof t);
        t.sin_family = AF_INET;
        t.sin_port = htons((unsigned short)atoi(argv[2]));
        inet_pton(AF_INET, argv[1], &t.sin_addr);
        s = socket(AF_INET, SOCK_STREAM, 0);
        if (s >= 0 && connect(s, (struct sockaddr *)&t, sizeof t) == 0) {
            n = snprintf(b, sizeof b, "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", argv[3], argv[1]);
            write(s, b, (size_t)n);
            while ((n = read(s, b, sizeof b - 1)) > 0) {
                if (!tot) { b[n] = 0; char *e = strchr(b, '\r'); if (e) *e = 0; printf("   %s\n", b); }
                tot += n;
            }
            printf("   %ld bytes recibidos\n", tot);
            ok("TCP por BN (GET)", tot > 0);
            close(s);
        } else ok("TCP connect", 0);
    }
    sleep(12);                                  /* que se alcance a leer antes de volver a la consola */
    return 0;
}
