; smpt.asm - trampolin de arranque de los demas nucleos (APs), para smp.c
;
; El nucleo 0 copia esto a 0x7000 y le manda a cada AP un INIT y dos SIPI con vector 0x07: el AP despierta en
; modo real en 0x0700:0000 (= 0x7000). Aqui pasa a modo protegido, prende PAE, carga las mismas tablas de
; paginas que el nucleo 0 (0x70000), el PAT con write-combining, EFER.LME, y salta a modo largo. Ahi toma la pila
; y la direccion de C que le dejo smp.c en 0x7F00.. y llama a ap_main(numero de nucleo).
;
; Se arranca un AP a la vez: los datos de 0x7F00 son de uno solo.

[bits 16]
[org 0x7000]

D_STACK equ 0x7F00                  ; pila del AP (64 bits)
D_ENTRY equ 0x7F08                  ; ap_main
D_ARG   equ 0x7F10                  ; numero de nucleo
D_CR3   equ 0x7F18                  ; tablas de paginas
D_ALIVE equ 0x7F20                  ; el AP escribe 1 aqui en cuanto entra (para saber que desperto)

start16:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov byte [D_ALIVE], 1
    lgdt [gdt_ptr]
    mov eax, cr0
    or  eax, 1
    mov cr0, eax
    jmp dword 0x08:pm32

[bits 32]
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax

    mov eax, cr4
    or  eax, (1 << 5) | (1 << 9) | (1 << 10)   ; PAE + OSFXSR + OSXMMEXCPT (igual que el nucleo 0)
    mov cr4, eax
    mov eax, [D_CR3]
    mov cr3, eax

    mov ecx, 0x277                  ; PAT: entrada 1 = write-combining (el framebuffer)
    mov eax, 0x00070106
    mov edx, 0x00070406
    wrmsr

    mov ecx, 0xC0000080             ; EFER: LME (y SCE, por si algun dia corre ring 3)
    rdmsr
    or  eax, (1 << 8) | 1
    wrmsr

    mov eax, cr0
    or  eax, (1 << 31) | (1 << 1)   ; PG + MP
    and eax, ~((1 << 2) | (1 << 3)) ; sin EM ni TS
    mov cr0, eax
    jmp 0x18:lm64

[bits 64]
lm64:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov rsp, [D_STACK]
    mov rdi, [D_ARG]
    mov rax, [D_ENTRY]
    call rax
.hang:
    cli
    hlt
    jmp .hang

align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF           ; 0x08 codigo 32 bits
    dq 0x00CF92000000FFFF           ; 0x10 datos
    dq 0x00AF9A000000FFFF           ; 0x18 codigo 64 bits
gdt_end:
gdt_ptr:
    dw gdt_end - gdt - 1
    dd gdt

times 0xF00 - ($ - $$) db 0         ; los datos de smp.c van en 0x7F00
