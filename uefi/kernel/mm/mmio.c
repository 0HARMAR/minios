/*
 * mmio.c - MMIO probe high-address uncached MMIO mapping.
 *
 * The loader identity-maps 0..4 GiB (plus the framebuffer).  The 9560 BAR0 is
 * at 0x6013124000, so MMIO probe installs a 2 MiB-page PD for the containing 1 GiB
 * region into the loader's PDPT.  Page tables live in low identity-mapped
 * memory, so the kernel can walk/modify them through CR3.
 *
 * This is deliberately small: only 4-level paging, only PML4[0] (below
 * 512 GiB), and only a fixed pool of four PD pages.  the page allocator will replace it with a
 * page allocator + a general mapper.
 */
#include "mmio.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;

#define PAGE_SIZE 4096ULL
#define ONE_GIB 0x40000000ULL
#define MMIO_PD_SLOTS 4

static u64 g_mmio_pd_pool[MMIO_PD_SLOTS][512]
    __attribute__((aligned(PAGE_SIZE)));
static unsigned int g_mmio_pd_used;

static u64 read_cr3(void)
{
    u64 value;

    __asm__ volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

static u64 read_cr4(void)
{
    u64 value;

    __asm__ volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}

static void write_cr3(u64 value)
{
    __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory");
}

void mmio_barrier(void)
{
    __asm__ volatile("mfence" : : : "memory");
}

static int mmio_map_common(unsigned long long phys, unsigned long long size,
                           volatile void **virt, u64 leaf_flags)
{
    u64 cr4;
    u64 cr3;
    u64 *pml4;
    u64 *pdpt;
    u64 region;
    u64 pml4_index;
    u64 pdp_index;
    u64 pd_phys;
    u64 end;
    int slot;
    int i;

    if (virt == (volatile void **)0 || size == 0)
        return -1;
    if (phys > ~0ULL - size)
        return -1;

    end = phys + size - 1;
    region = phys & ~(ONE_GIB - 1);
    if (end > region + ONE_GIB - 1)
        return -1; /* crosses a 1 GiB region; MMIO probe maps one at a time */

    cr4 = read_cr4();
    if ((cr4 & (1ULL << 12)) != 0)
        return -2; /* 5-level paging not handled by MMIO probe */

    pml4_index = (phys >> 39) & 0x1FFULL;
    if (pml4_index != 0)
        return -3; /* MMIO probe only maps below 512 GiB */

    cr3 = read_cr3() & ~(PAGE_SIZE - 1);
    pml4 = (u64 *)(unsigned long)cr3;
    if ((pml4[0] & 1u) == 0)
        return -4;

    pdpt = (u64 *)(unsigned long)(pml4[0] & ~(PAGE_SIZE - 1));
    pdp_index = (phys >> 30) & 0x1FFULL;

    if ((pdpt[pdp_index] & 1u) != 0) {
        pd_phys = pdpt[pdp_index] & ~(PAGE_SIZE - 1);
        for (i = 0; i < MMIO_PD_SLOTS; i++) {
            if ((u64)(unsigned long)g_mmio_pd_pool[i] == pd_phys) {
                *virt = (volatile void *)(unsigned long)phys;
                return 0;
            }
        }
        return -5; /* foreign mapping; do not clobber it */
    }

    slot = -1;
    for (i = 0; i < MMIO_PD_SLOTS; i++) {
        if ((g_mmio_pd_used & (1u << i)) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0)
        return -6;

    g_mmio_pd_used |= 1u << slot;

    for (i = 0; i < 512; i++)
        g_mmio_pd_pool[slot][i] =
            (region + ((u64)i << 21)) | leaf_flags;

    pdpt[pdp_index] = (u64)(unsigned long)g_mmio_pd_pool[slot] | 0x3ULL;

    mmio_barrier();
    write_cr3(read_cr3());
    mmio_barrier();

    *virt = (volatile void *)(unsigned long)phys;
    return 0;
}

int mmio_map(unsigned long long phys, unsigned long long size,
             volatile void **virt)
{
    return mmio_map_common(phys, size, virt, 0x93ULL); /* P|W|PCD|PS */
}

int mmio_map_wb(unsigned long long phys, unsigned long long size,
                volatile void **virt)
{
    return mmio_map_common(phys, size, virt, 0x83ULL); /* P|W|PS, cacheable */
}

unsigned int mmio_read32(volatile void *base, unsigned int offset)
{
    return *(volatile u32 *)((volatile u8 *)base + offset);
}

void mmio_write32(volatile void *base, unsigned int offset,
                  unsigned int value)
{
    *(volatile u32 *)((volatile u8 *)base + offset) = value;
}
