/* mmio.c - mapea registros de dispositivos PCI (BAR) en el espacio de direcciones
 *
 * entry.asm deja identidad con paginas de 2 MB en el primer GB. Los BAR suelen estar
 * entre 2 y 4 GB, asi que se agregan paginas de 2 MB sin cache (PCD) en las tablas.
 */
#include "kernel.h"

#ifdef __x86_64__

#define PML4 ((volatile u64 *)0x70000)

/* tablas nuevas (PDPT o PD) para lo que no estaba mapeado: 4 KB cada una */
static u64 extra_pt[12][512] __attribute__((aligned(4096)));
static int nextra;

static volatile u64 *sub_table(volatile u64 *t, unsigned idx)
{
    if (!(t[idx] & 1)) {
        u64 *n;
        if (nextra >= 12)
            return NULL;
        n = extra_pt[nextra++];
        t[idx] = (u64)(unsigned long)n | 3;
    }
    return (volatile u64 *)(unsigned long)(t[idx] & 0x000FFFFFFFFFF000ULL);
}

/* QEMU con 4 GB o mas pone el BAR de 64 bits de virtio muy arriba (p. ej. 0xC000000000 = 768 GB): se aceptan
 * direcciones de 48 bits (256 TB), con su PDPT y su PD si hacen falta. Identidad: la direccion virtual = la fisica. */
void *map_mmio(u64 phys, u32 size)
{
    u64 first = phys >> 21, last = (phys + size - 1) >> 21, p;

    if (!size || phys + size > 0x1000000000000ULL)
        return NULL;
    for (p = first; p <= last; p++) {
        volatile u64 *pdpt, *pd;
        unsigned l4 = (unsigned)(p >> 18) & 511, l3 = (unsigned)(p >> 9) & 511, idx = (unsigned)p & 511;
        pdpt = sub_table(PML4, l4);
        if (!pdpt)
            return NULL;
        pd = sub_table(pdpt, l3);
        if (!pd)
            return NULL;
        if (l4 == 0 && l3 == 0 && idx == 0)
            continue;                           /* el primer 2 MB va en paginas de 4 KB */
        if (!(pd[idx] & 1))
            pd[idx] = (p << 21) | 0x93;         /* P | RW | PS | PCD */
    }
    {
        u64 cr3;
        __asm__ volatile("mov %%cr3, %0; mov %0, %%cr3" : "=r"(cr3) : : "memory");
    }
    return (void *)(unsigned long)phys;
}

#else   /* ARCH=32: sin paginacion, la direccion fisica ya es accesible */

void *map_mmio(u64 phys, u32 size)
{
    if (!size || phys + size > 0x100000000ULL)
        return NULL;
    return (void *)(unsigned long)phys;
}

#endif
