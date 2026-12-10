/* ruby_meta.c - RUBY.BIN: el METAPAQUETE de Ruby. No es un programa: es la lista de lo que trae.
 * PKG lee su ficha (Contains:) y baja MRUBY.BIN e IRB.BIN; no intenta ejecutarlo. Si alguien lo corre a mano
 * con RUNBIN, solo explica eso. */
#include "kapi.h"
#include "mod_head.h"
#include "sys/binmeta.h"

BIN_META("Description: [ruby] Ruby para BASIC-OS: mruby 3.3 + IRB + modulo BOS (la kapi en Ruby)\n"
         "Contains: [mruby, irb]\n"
         "Version: 3.3.0\n");

int mod_main(const struct kapi *k)
{
    k->print("\nRUBY es un metapaquete: instalalo con PKG y te baja MRUBY.BIN (corre .rb) e IRB.BIN (Ruby interactivo).\n"
             "Luego:  RUNBIN \"HD0.1:/APPS/IRB.BIN\"   o   RUNBIN \"HD0.1:/APPS/MRUBY.BIN\",\"HOLA.RB\"\n");
    return 0;
}
