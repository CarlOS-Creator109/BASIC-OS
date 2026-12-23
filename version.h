/* version.h - la version del sistema en UN solo lugar (arranque, logo y terminal en ventana). GPL-3.0-or-later. */
#ifndef PCB_VERSION_H
#define PCB_VERSION_H
/* 0007: sigue a la 0654, que cuenta como la 0006 (se comio la 4, la 5 y la 6 de golpe). Trae: AHCI propio, MIDI, BASIC
 * tokenizado, apps de ventana en el segundo nucleo, TCP que se queda abierto, COSMOS con redirecciones, ERROR GRAVE con
 * nombres de funcion, y mas en ARCHIVOS, el escritorio y CONFIG. */
#define PCB_VERSION "0007"
/* La etapa de la entrega: "" en la final, "PRE-RELEASE 1", "PRE-RELEASE 2"... mientras se prueba. Sale al arrancar y en
 * la terminal del escritorio (PCB_NOMBRE), para que quien pruebe sepa que todavia no es la final. PCB_VERSION no cambia:
 * es la que usan el Makefile y las etiquetas. Sin comentarios en la linea de PCB_ETAPA: la lee el Makefile. */
#define PCB_ETAPA   ""
/* 0007 release final (19 de diciembre de 2026): solo la version. Con etapa seria
 * #define PCB_NOMBRE PCB_VERSION " " PCB_ETAPA  y  #define PCB_NOMBRE_TERM PCB_ETAPA " " PCB_VERSION */
#define PCB_NOMBRE  PCB_VERSION
#define PCB_NOMBRE_TERM PCB_VERSION
#endif
