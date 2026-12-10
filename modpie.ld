/* modpie.ld - enlaza un modulo de /SYS como ELF64 PIE: sin direccion fija, el kernel lo pone
 * donde quiera y elf64_load aplica las reubicaciones. El equivalente de mod.ld sin MODBASE. */
ENTRY(mod_main)
SECTIONS
{
    . = SIZEOF_HEADERS;              /* las cabeceras ELF van dentro del primer PT_LOAD */
    __mod_base = .;
    .header : { KEEP(*(.header)) KEEP(*(.header.icon)) KEEP(*(.header.meta)) }
    .text   : { *(.text) *(.text.*) }
    .rodata : ALIGN(4) { *(.rodata) *(.rodata.*) }
    .dynamic : ALIGN(8) { *(.dynamic) }
    .rela.dyn : ALIGN(8) { *(.rela.dyn) *(.rela.*) }
    .init_array : ALIGN(8) {
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) KEEP(*(.ctors))
        __init_array_end = .;
    }
    .data   : ALIGN(4) { *(.data) *(.data.*) }
    .got    : ALIGN(8) { *(.got) *(.got.plt) }
    __mod_filled = .;
    .bss    : ALIGN(16) { *(.bss) *(.bss.*) *(COMMON) }
    . = ALIGN(16);
    __mod_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.dynsym) *(.dynstr) *(.hash) *(.gnu.hash) }
}
