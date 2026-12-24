/* binmeta.h - ficha de un programa de la tienda, dentro del propio .BIN
 *
 * Un .BIN puede llevar un bloque 'BMTA' con texto en campos "Clave: valor", una linea por campo. PKG lo busca
 * en el archivo despues de bajarlo (o al leerlo del disco) y lo usa para saber que mas hace falta. La ficha va
 * DENTRO del programa a proposito: asi viaja con el, no depende de que el hub la tenga apuntada, y vale igual
 * para un .BIN que te pasaron en un USB.
 *
 *   #include "mod_head.h"
 *   #include "sys/binmeta.h"
 *   BIN_META("Description: [video] Reproductor de video con FFmpeg\n"
 *            "Dependences: [mplayav1]\n");
 *
 * Campos que entiende PKG (el resto se guardan y no estorban):
 *
 *   Description:  una linea. Si empieza con [etiqueta], PKG la usa para filtrar con T, igual que la del hub.
 *   Dependences:  [a, b, c]   otros paquetes que hacen falta para que este funcione. PKG los busca en la lista
 *                 del hub POR PARECIDO (sin distinguir mayusculas ni extension), los instala si faltan y
 *                 despues abre el que pediste. Tambien se acepta escrito "Dependencies:".
 *   Contains:     [a, b, c]   esto es un METAPAQUETE: no es un programa, es una lista. PKG instala lo que
 *                 nombra y no intenta ejecutar nada. Sirve para empaquetar varias cosas de un tiron
 *                 (por ejemplo RUBY = mruby + irb + la kapi en Ruby).
 *   Version:, Author: (o Autor:), License: (o Licencia:)   texto libre. En un disco BOSFS, PKG los deja como atributos
 *                 del archivo (VERSION, AUTOR, LICENCIA, DESCRIPCION); ATTR los muestra y FIND los busca.
 *
 * Los nombres de las listas van sin extension y sin importar mayusculas: "netsurf", "NETSURF.BIN" y
 * "NetSurf" valen igual. Las comas y los espacios separan; los corchetes son opcionales.
 *
 * El bloque se busca por su firma dentro del archivo, asi que da igual donde lo ponga el enlazador.
 */
#ifndef BINMETA_H
#define BINMETA_H

#define BMTA_MAGIC 0x41544D42u              /* 'BMTA' */
#define BMTA_VER   1u
#define BMTA_TEXT  480

struct bin_meta {
    unsigned int magic;
    unsigned int version;
    char text[BMTA_TEXT];
};

#define BIN_META(txt)                                                                            \
    __attribute__((section(".header.meta"), used, aligned(4)))                                   \
    static const struct bin_meta bin_meta_block = { BMTA_MAGIC, BMTA_VER, txt }

#endif
