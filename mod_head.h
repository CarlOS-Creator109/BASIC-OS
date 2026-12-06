/* mod_head.h - cabecera comun de los modulos de /SYS: se incluye una vez por modulo
 *
 * Solo hace falta en el formato PCBM plano (direccion de enlace fija). Si el modulo se compila
 * como ELF64 PIE (-DMOD_ELF), la cabecera sobra: el propio ELF trae la entrada y el tamano, y
 * sus .long con direcciones absolutas no se pueden reubicar. */
#ifndef MOD_HEAD_H
#define MOD_HEAD_H
#ifndef MOD_ELF
__asm__(".section .header,\"a\"\n"
        ".long 0x4D424350\n"        /* 'PCBM' */
        ".long __mod_end\n"
        ".long mod_main\n"
        ".long MODBASE\n"           /* direccion de carga: el kernel la lee antes de cargar */
        ".text\n");
#endif
#endif
