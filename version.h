/* version.h - la version del sistema en UN solo lugar (arranque, logo y terminal en ventana). GPL-3.0-or-later. */
#ifndef PCB_VERSION_H
#define PCB_VERSION_H
/* 0654: esta entrega se comio tres versiones de golpe (la 4, la 5 y la 6), asi que lleva las
 * tres en el nombre en vez de fingir que fue una. Trae: paleta de 256 con temas, modulos de /SYS
 * en ELF, el anillo 3 funcionando en hardware real (el STAR estaba mal para AMD), fuentes en
 * /SYS con cirilico, kanas y texturas, prompt estilo Unix y busybox. */
#define PCB_VERSION "0654"
/* La etapa de la entrega: "" en la final, "PRE-RELEASE 1", "PRE-RELEASE 2"... mientras se prueba. Sale al arrancar y en
 * la terminal del escritorio (PCB_NOMBRE), para que quien pruebe sepa que todavia no es la final. PCB_VERSION no cambia:
 * es la que usan el Makefile y las etiquetas. */
#define PCB_ETAPA   "PRE-RELEASE 2"
#define PCB_NOMBRE  PCB_VERSION " " PCB_ETAPA
/* en la terminal del escritorio la etapa va primero: "PRE-RELEASE 2 0654". En la final: #define PCB_NOMBRE_TERM PCB_VERSION */
#define PCB_NOMBRE_TERM PCB_ETAPA " " PCB_VERSION
#endif
