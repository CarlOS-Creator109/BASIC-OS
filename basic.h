/* basic.h - interprete de BASIC y la capa de plataforma que necesita */
#ifndef BASIC_H
#define BASIC_H

/* Interprete (basic.c) */
void basic_init(void);
int  basic_exec_line(char *line);   /* devuelve 1 si ejecuto un comando directo */
void basic_banner(void);
void basic_prompt(void);            /* la ruta y "basic@os READY #:" (dos lineas) */
const char *basic_cwd(void);        /* carpeta actual, siempre empezando por '/' */
int  basic_bytes_free(void);

/* Plataforma: la implementa el kernel (kernel.c) o el arnes de pruebas */
void         plat_putc(char c);
int          plat_col(void);
void         plat_clear(void);
/* temas de color. n >= 0: poner ese tema. n < 0: no cambiar nada.
 * En los dos casos deja en 'nombre' el del tema que quedo puesto.
 * Devuelve cuantos temas hay, o -1 si n no vale. */
int          plat_tema(int n, char *nombre, int max);
void         plat_run3_inline(void);
/* EEGS: vuelve a poner la pantalla de la B ondeando con TODOS los mensajes de carga.
 * Devuelve cuantos mostro, o 0 si aqui no hay pantalla grafica (entonces BASIC los lista). */
int          plat_eegs(void);
const char  *plat_eegs_msg(int i);    /* el mensaje i, o 0 cuando se acaban */
/* Capa de encima de la consola. op: 0 apagar, 1 encender, 2 poner celda (r,c,glifo,tinta),
 * 3 limpiar. Devuelve 0 si bien, <0 si no se pudo. */
int          plat_capa(int op, int r, int c, int g);   /* el siguiente plat_run3 escribe en esta consola, sin cambiar de pantalla */
void         plat_color(int fg, int bg);
int          plat_readline(char *buf, int max);
int          plat_desk_monitor(char *out);                     /* resolucion pedida por CONFIG (kapi 23) */
int          plat_break(void);        /* 1 si el usuario pulso ESC */
void         plat_reboot(void);
int          plat_peek(unsigned int addr);
void         plat_poke(unsigned int addr, int val);
unsigned int plat_seed(void);
int          plat_pci_line(int i, char *out);
int          plat_ram_line(int i, char *out);
int          npa_line(int i, char *out);                      /* user.c: linea i del comando NPA */
int          plat_run3(const char *spec, const char *args);  /* RUN3: programa ELF en ring 3 */
int          plat_ring3(void);        /* RING 3: abre o retoma el BASIC de anillo 3 (consola virtual) */
int          plat_ring_state(void);   /* 1 = hay un BASIC de anillo 3 en pausa */
int          plat_task_line(int i, char *out);  /* linea i del comando TAREAS, 0 = no hay mas */
int          plat_nucleos(const char *arg);     /* NUCLEOS [SMP|AYUDANTES|UNO] */
unsigned int plat_ms(void);                     /* TIMER: milisegundos desde el arranque */
int          plat_medir(int prueba, const char *arg, char *out);   /* MEDIR: 0 disco, 1 memoria -> una linea */
int          plat_cache(int op, char *out);     /* CACHE [VACIAR|OFF|ON] */
int          plat_crash(int n);                 /* CRASH 0|6|13|14: prueba la Purple Display (solo 64 bits) */
int          plat_zona(const char *arg);        /* ZONA [-6|5.5|UTC|LOCAL] (solo 64 bits); -1 = no se entendio */
void         plat_disco(int op, char *out);     /* DISCO [AHCI [ESCRIBE]|BIOS] (out: 240) */
int          plat_perfil_on(void);              /* PERFIL ON: 0 bien, -1 no hay RAM */
int          plat_perfil_line(int i, int top, char *out);   /* PERFIL [n]: linea i del informe, 0 = no hay mas */
int          plat_drive_line(int i, char *out);  /* linea de DRIVES, 0 = no hay mas */
const char  *plat_audio_info(void);             /* estado del audio (texto) */
int          plat_mouse(int what);              /* 0 = x, 1 = y (coordenadas de PLOT), 2 = botones */
int          plat_inkey(void);        /* tecla pendiente (0 = ninguna), sin esperar */
void         plat_beep(int ms, int hz);
void         plat_sleep(int ms);
int          plat_sound(int kind, int hz, int arg, int ms);   /* 1 = sono; 0 = no hay tarjeta */
void         plat_sndwait(void);                              /* espera a que acaben las voces (ESC corta) */
int          plat_cd_toc(int i, char *out);                   /* linea de pista i; 0 = fin; <0 = error */
int          plat_cd_play(int track);                         /* 0 = bien, <0 = error */
void         plat_cd_stop(void);
int          plat_cd_eject(void);
int          plat_cd_status(int *track, int *secs);           /* 1 = suena */
int          plat_bmg(int op, int a, int b, int c, const char *s);  /* BMG (bmg.c): sprites; <0 = error */
int          plat_keydown(int code);
int          plat_copy(const char *from, const char *to);     /* CP: copia un archivo (destino BFS); FS_* */                         /* 1 si la tecla esta apretada (KEYDOWN) */
int          plat_keyb(const char *arg);                     /* KEYB [ES|LA|US]; <0 = no existe */
void         plat_stall(int sec);
void         plat_lag(void);                                 /* LAG: medidor de trabas */
int          plat_monitor(const char *arg);                  /* MONITOR [W,H | AUTO | BIOS]; <0 = argumento malo */
int          plat_font(const char *arg);                     /* LETRA [0-4]; <0 = argumento malo */
int          plat_exec(const char *name);
int          plat_runbin(const char *spec);                   /* RUNBIN: programa de la tienda desde el disco */                     /* ejecuta un modulo de /SYS; <0 = error */
void         plat_locate(int col, int row);
void         basic_load_text(const char *text, int n);        /* reemplaza el programa en memoria */
int          basic_do(const char *stmt);                      /* sentencia suelta, sin READY ni tocar el estado (0 / -1) */
int          basic_eval(const char *e, int *val);             /* expresion numerica suelta (0 / -1) */
/* Graficos: coordenadas logicas, origen arriba a la izquierda. c = 0-15 (C64), -1 = color de texto */
int          plat_gfx_w(void);        /* 0 si no hay modo grafico */
int          plat_gfx_h(void);
void         plat_plot(int x, int y, int c);
void         plat_hline(int x1, int x2, int y, int c);

#endif
