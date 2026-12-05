/* pw.h - la clave de sudo: guardarla hasheada y comprobarla. GPL-2.0-or-later.
 *
 * Lo incluye el kernel (user.c, syscalls 401 y 403) y la prueba del host (tools/pwtest.c, "make pw-test"),
 * asi que esta en su propio archivo: lo que corre en la maquina es exactamente lo que se prueba.
 * Hace falta, ya definido: u8/u32/u64, memcpy, sha256_hex (sha256.h), fs_read/fs_write/fs_mkdir,
 * plat_seed() y irq_ticks.
 */
#ifndef PW_H
#define PW_H

/* ---- la clave de sudo ----------------------------------------------------------------------------
 * Antes se guardaba en TEXTO PLANO en HD0.1:/ETC/SUDO.PW. El guardia de abajo (secret_path) solo tapa el
 * archivo ante los programas de anillo 3 que no son root: cualquier cosa de anillo 0 (el BASIC de la imagen
 * normal, un .BIN de la tienda, FILES) lo leia tal cual. Un  TYPE "HD0.1:/ETC/SUDO.PW"  desde el READY.
 * imprimia la contrasena en pantalla.
 *
 * Ahora se guarda el HASH: una linea  "BOSPW1 <sal> <hash>"  con
 *      hash = sha256 aplicado PW_ITERS veces sobre (sal + clave)
 * Leer el archivo ya no sirve para entrar. La sal hace que dos sistemas con la misma clave tengan hashes
 * distintos, y las vueltas encarecen probar claves una por una.
 *
 * El limite de intentos tambien estaba en el lado equivocado: los 3 intentos los contaba user/sudo.c, o sea
 * el programa. Un programa cualquiera podia llamar al syscall 401 en un bucle sin espera ni castigo. Ahora
 * lo cuenta el KERNEL: a partir del tercer fallo seguido el syscall no vuelve a mirar la clave hasta que
 * pase el tiempo de espera (que crece con cada fallo). No se duerme dentro del kernel a proposito: dormir
 * congelaria el sistema y, con ESC, el que espera podria saltarse el castigo.
 */
#define PW_FILE  "HD0.1:/ETC/SUDO.PW"
#define PW_TAG   "BOSPW1 "
#define PW_ITERS 16384
#define PW_SALTL 16

static int pw_fails;                            /* fallos seguidos */
static u64 pw_until;                            /* hasta cuando no se mira la clave (irq_ticks) */

static void pw_hash(const char *salt, const char *pw, char *out /* 65 */)
{
    char buf[160];
    int i, n = 0, k;
    for (i = 0; salt[i] && n < 32; i++) buf[n++] = salt[i];
    for (i = 0; pw[i] && n < 150; i++) buf[n++] = pw[i];
    sha256_hex((const u8 *)buf, (u32)n, out);
    for (k = 0; k < PW_ITERS; k++) {
        char t[65];
        memcpy(t, out, 65);
        sha256_hex((const u8 *)t, 64, out);
    }
}

/* compara sin cortar en la primera diferencia (que no se pueda medir cuanto acerto) */
static int pw_same(const char *a, const char *b, int n)
{
    int i, d = 0;
    for (i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

/* lee el archivo y parte la linea. 1 = hay hash (sal y hash llenos); 0 = formato viejo en texto plano
 * (la clave queda en plano[]); -1 = no hay archivo (vale la de fabrica, "bos") */
static int pw_load(char *salt /* 33 */, char *hash /* 65 */, char *plano /* 64 */)
{
    char f[160];
    unsigned tot = 0;
    int n, i, j;
    n = fs_read(PW_FILE, f, (int)sizeof f - 1, &tot);
    if (n < 0)
        return -1;
    if (n > (int)sizeof f - 1) n = (int)sizeof f - 1;
    f[n] = 0;
    while (n > 0 && (f[n - 1] == '\n' || f[n - 1] == '\r' || f[n - 1] == ' ')) f[--n] = 0;
    for (i = 0; PW_TAG[i]; i++)
        if (f[i] != PW_TAG[i]) {                /* formato viejo: la linea entera es la clave */
            for (j = 0; j < n && j < 63; j++) plano[j] = f[j];
            plano[j] = 0;
            return 0;
        }
    i = (int)sizeof PW_TAG - 1;
    for (j = 0; f[i] && f[i] != ' ' && j < 32; i++) salt[j++] = f[i];
    salt[j] = 0;
    while (f[i] == ' ') i++;
    for (j = 0; f[i] && j < 64; i++) hash[j++] = f[i];
    hash[j] = 0;
    return (j == 64 && salt[0]) ? 1 : -1;       /* linea estropeada: como si no hubiera archivo */
}

/* escribe "BOSPW1 <sal> <hash>" con una sal nueva */
static int pw_store(const char *pw)
{
    char salt[PW_SALTL + 1], hash[65], line[160];
    static const char hx[] = "0123456789abcdef";
    u64 r;
    int i, k = 0;
    r = ((u64)plat_seed() << 32) ^ (u64)plat_seed() ^ irq_ticks;       /* la sal solo tiene que ser distinta */
    for (i = 0; i < PW_SALTL; i++) {
        salt[i] = hx[r & 15];
        r = r * 6364136223846793005ull + 1442695040888963407ull;
    }
    salt[PW_SALTL] = 0;
    pw_hash(salt, pw, hash);
    for (i = 0; PW_TAG[i]; i++) line[k++] = PW_TAG[i];
    for (i = 0; salt[i]; i++) line[k++] = salt[i];
    line[k++] = ' ';
    for (i = 0; hash[i]; i++) line[k++] = hash[i];
    line[k++] = '\n';
    line[k] = 0;
    fs_mkdir("HD0.1:/ETC");
    return fs_write(PW_FILE, line, (unsigned)k) ? -5 : 0;
}

#endif
