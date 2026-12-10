/* mod.ld - enlaza un modulo de /SYS a MODBASE (se pasa con --defsym=MODBASE=0x...) */
ENTRY(mod_main)
SECTIONS
{
    . = MODBASE;
    __mod_base = .;                    /* inicio del modulo (la libc lo usa; en un .BIN reubicable se corrige) */
    .header : { KEEP(*(.header)) KEEP(*(.header.icon)) KEEP(*(.header.meta)) }
    .text   : { *(.text) *(.text.*) }
    .rodata : ALIGN(4) { *(.rodata) *(.rodata.*) }
    .init_array : ALIGN(8) {           /* constructores de C (__attribute__((constructor))): los corre libc_start */
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) KEEP(*(.ctors))
        __init_array_end = .;
    }
    .data   : ALIGN(4) { *(.data) *(.data.*) }
    __mod_filled = .;
    .bss    : ALIGN(16) { *(.bss) *(.bss.*) *(COMMON) }
    . = ALIGN(16);
    __mod_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
