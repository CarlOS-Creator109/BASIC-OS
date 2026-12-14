/* linker.ld - el kernel se carga y ejecuta en 0x10000 */
ENTRY(_start)

SECTIONS
{
    . = 0x10000;

    .text : {
        __text_start = .;
        *(.text)
        *(.text.*)
        __text_end = .;
    }

    .rodata : ALIGN(4) {
        *(.rodata)
        *(.rodata.*)
    }

    .data : ALIGN(4) {
        *(.data)
        *(.data.*)
    }

    . = 0x100000;                       /* bss y pila sobre 1 MB: abajo queda sitio para el codigo */

    .bss : ALIGN(4096) {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        __bss_end = .;
    }

    .stack (NOLOAD) : ALIGN(16) {
        *(.stack)
    }
    __kernel_end = .;
    /* los modulos de /SYS empiezan en 0x300000 (GUI.SYS): el bss y la pila del kernel no pueden llegar ahi */
    ASSERT(__kernel_end <= 0x300000, "el kernel (bss + pila) pisa la ranura de GUI.SYS en 0x300000")

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
