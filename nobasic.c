/* nobasic.c - BOS Kernel (kernel minimo): el kernel SIN el BASIC de ring 0.
 *
 * El BOS completo trae basic.c dentro del kernel (arranca directo al READY.). El BOS Kernel no: al terminar de arrancar
 * lanza un proceso "init" en ring 3, como Linux. Ese init es el BASIC de ring 3 (BASIC3.ELF, el mismo basic.c), o lo
 * que diga HD0.1:/ETC/INIT (una linea: ruta y argumentos), o busybox sh. Si init termina, se vuelve a lanzar.
 * Aqui quedan solo los 7 simbolos que el resto del kernel le pedia a basic.c. */
#include "kernel.h"
#include "fs.h"
#include "version.h"

char net_args[160];                         /* K->args: los modulos (BN, NET...) lo siguen usando */

void basic_init(void) {}
void basic_banner(void) {}
void basic_prompt(void) { vga_puts("\nbasic@os READY #:\n"); }   /* sin interprete: solo el prompt */
const char *basic_cwd(void) { return "/"; }
int  basic_exec_line(char *line) { (void)line; return 0; }
int  basic_do(const char *stmt) { (void)stmt; return -1; }
int  basic_eval(const char *e, int *val) { (void)e; *val = 0; return -1; }
void basic_load_text(const char *text, int n) { (void)text; (void)n; }

/* el bucle de arranque del BOS Kernel: init en ring 3, para siempre */
int kbd_getc(void);
void mini_init_loop(void)
{
    static const char *const def[] = { "HD0.1:/BIN/BASIC3.ELF", "HD0.1:/BIN/BUSYBOX.ELF", 0 };
    char cfg[160], spec[100];
    const char *args = "";
    unsigned total = 0;
    int i, n, r;
    vga_puts("\nBOS KERNEL " PCB_VERSION ": EL KERNEL SOLO, SIN EL BASIC DE RING 0.\n");
    vga_puts("TODO CORRE EN RING 3. INIT = HD0.1:/ETC/INIT O /BIN/BASIC3.ELF.\n\n");
    for (;;) {
        n = fs_read("HD0.1:/ETC/INIT", cfg, sizeof cfg - 1, &total);
        r = -1;
        if (n > 0) {                            /* "HD0.1:/BIN/BUSYBOX.ELF sh" */
            cfg[n] = 0;
            for (i = 0; cfg[i] && cfg[i] != ' ' && cfg[i] != '\n' && cfg[i] != '\r' && i < 99; i++) spec[i] = cfg[i];
            spec[i] = 0;
            args = cfg + i;
            while (*args == ' ') args++;
            for (i = 0; args[i]; i++) if (args[i] == '\n' || args[i] == '\r') { ((char *)args)[i] = 0; break; }
            vga_puts("INIT: "); vga_puts(spec); vga_puts("\n");
            r = user_run(spec, args);
        }
        for (i = 0; r < 0 && def[i]; i++) {
            vga_puts("INIT: "); vga_puts(def[i]); vga_puts("\n");
            r = user_run(def[i], i ? "sh" : "");
        }
        if (r < 0) {
            vga_puts("\nNO HAY INIT: FALTA HD0.1:/BIN/BASIC3.ELF (Y BUSYBOX). PULSA UNA TECLA PARA REINTENTAR.\n");
            kbd_getc();
        } else
            vga_puts("\n[INIT TERMINO: SE VUELVE A LANZAR]\n");
    }
}

/* K->saved (programas guardados con SAVE): en el BOS Kernel no hay SAVE de ring 0 */
int store_load(const char *name, char *buf, int max) { (void)name; (void)buf; (void)max; return -1; }
