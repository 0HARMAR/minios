/*
 * dma.c - DMA allocator over the low physical page allocator, plus an
 * optional high-memory window for 9560 dynamic TX queues.
 *
 * x86 DMA is cache-coherent; the barriers are for CPU/device ordering, not
 * cache flushes.
 */
#include "dma.h"
#include "page.h"
#include "mmio.h"
#include "log.h"

#define PAGE_SIZE 4096UL
#define HIGH_WINDOW_SIZE (64UL * 1024 * 1024)
#define EFI_CONVENTIONAL_MEMORY 7u

struct efi_mem_desc_min {
    unsigned int type;
    unsigned int pad;
    unsigned long long physical_start;
    unsigned long long virtual_start;
    unsigned long long page_count;
    unsigned long long attributes;
};

static int high_active;
static unsigned long long high_base;
static unsigned long long high_next;
static unsigned long long high_end;

static void *dma_alloc_common(unsigned long size, unsigned long align,
                              unsigned long long *phys, int allow_high)
{
    unsigned long pages;
    unsigned long align_pages;
    unsigned long p;
    unsigned long long pa;

    if (size == 0 || phys == (unsigned long long *)0)
        return (void *)0;

    if (allow_high && high_active && high_next + size <= high_end) {
        pa = high_next;
        if (align > PAGE_SIZE)
            pa = (pa + align - 1) & ~(align - 1);
        if (pa + size > high_end)
            return (void *)0;
        high_next = pa + ((size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1));
        *phys = pa;
        return (void *)(unsigned long)pa;
    }

    pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    if (align <= PAGE_SIZE)
        align_pages = 1;
    else
        align_pages = (align + PAGE_SIZE - 1) / PAGE_SIZE;

    p = 1;
    while (p < align_pages)
        p <<= 1;
    align_pages = p;

    pa = page_alloc_pages(pages, align_pages);
    if (pa == 0)
        return (void *)0;

    *phys = pa;
    return (void *)(unsigned long)pa;
}

void *dma_alloc(unsigned long size, unsigned long align,
                unsigned long long *phys)
{
    return dma_alloc_common(size, align, phys, 1);
}

void *dma_alloc_low(unsigned long size, unsigned long align,
                    unsigned long long *phys)
{
    return dma_alloc_common(size, align, phys, 0);
}

void dma_high_enable(int on)
{
    high_active = on;
}

int dma_high_active(void)
{
    return high_active;
}

/* One-shot high allocation for the AUTH TB bounce buffer. */
void *minios_high_dma_alloc(unsigned long size, unsigned long align,
                            unsigned long long *phys)
{
    void *v;

    high_active = 1;
    v = dma_alloc(size, align, phys);
    high_active = 0;
    return v;
}

/*
 * Find one free EfiConventionalMemory range above 4 GiB and identity-map a
 * 64 MiB window with 2 MiB pages.  This is only used for the dynamic TXQ
 * TFD/BC allocations, not for kmalloc or the low command queue.
 */
int dma_high_init(const struct minios_boot_info *bi)
{
    const unsigned char *base;
    unsigned long long count;
    unsigned long long i;
    volatile void *virt;
    unsigned long long start, bytes, end;

    if (!bi || bi->memory_map == 0 || bi->memory_map_desc_size == 0)
        return -1;

    base = (const unsigned char *)(unsigned long)bi->memory_map;
    count = bi->memory_map_size / bi->memory_map_desc_size;
    int logged = 0;

    for (i = 0; i < count; i++) {
        const struct efi_mem_desc_min *d =
            (const struct efi_mem_desc_min *)(base + i * bi->memory_map_desc_size);

        /* BootServices memory is free after ExitBootServices; Linux uses it too. */
        start = d->physical_start;
        bytes = d->page_count * PAGE_SIZE;
        if (start >= 0x100000000ULL && logged < 24) {
            klog("MEMMAP: type=%u start=0x%llx pages=%llu\n",
                 d->type, start, d->page_count);
            logged++;
        }
        if (d->type != EFI_CONVENTIONAL_MEMORY && d->type != 2 &&
            d->type != 3 && d->type != 4 && d->type != 9)
            continue;
        if (bytes < HIGH_WINDOW_SIZE)
            continue;
        if (start > ~0ULL - bytes)
            continue;
        end = start + bytes;
        if (end <= 0x200000000ULL)
            continue;
        /* Pick a window at/above 8 GiB inside a larger region. */
        if (start < 0x200000000ULL)
            start = 0x200000000ULL;
        start = (start + 0x1FFFFFULL) & ~0x1FFFFFULL;
        if (start + HIGH_WINDOW_SIZE > end)
            continue;
        /* mmio_map maps one 1 GiB region; stay inside it. */
        if ((start & ~0x3FFFFFFFULL) != ((start + HIGH_WINDOW_SIZE - 1) & ~0x3FFFFFFFULL))
            continue;
        if (mmio_map_wb(start, HIGH_WINDOW_SIZE, &virt) != 0)
            continue;
        high_base = start;
        high_next = start;
        high_end = start + HIGH_WINDOW_SIZE;
        klog("MEM: high DMA phys=0x%llx size=%llu MiB\n",
             start, (unsigned long long)(HIGH_WINDOW_SIZE >> 20));
        (void)virt;
        return 0;
    }
    return -1;
}

void dma_free(void *virt, unsigned long size)
{
    unsigned long pages;
    unsigned long long pa;

    if (virt == (void *)0 || size == 0)
        return;

    pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    pa = (unsigned long long)(unsigned long)virt;
    if (high_end && pa >= high_base && pa < high_end)
        return; /* high-window allocations are intentionally not recycled */
    page_free_pages(pa, pages);
}

void dma_barrier(void)
{
    __asm__ volatile("mfence" : : : "memory");
}
