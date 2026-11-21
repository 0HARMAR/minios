/*
 * dma.c - DMA allocator DMA wrapper over the physical page allocator.
 *
 * x86 DMA is cache-coherent; the barriers are for CPU/device ordering, not
 * cache flushes.  The 9560 supports 64-bit DMA, but DMA allocator keeps buffers below
 * 4 GiB so the low identity map is enough.
 */
#include "dma.h"
#include "page.h"

#define PAGE_SIZE 4096UL

void *dma_alloc(unsigned long size, unsigned long align,
                unsigned long long *phys)
{
    unsigned long pages;
    unsigned long align_pages;
    unsigned long p;
    unsigned long long pa;

    if (size == 0 || phys == (unsigned long long *)0)
        return (void *)0;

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

void dma_free(void *virt, unsigned long size)
{
    unsigned long pages;
    unsigned long long pa;

    if (virt == (void *)0 || size == 0)
        return;

    pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    pa = (unsigned long long)(unsigned long)virt;
    page_free_pages(pa, pages);
}

void dma_barrier(void)
{
    __asm__ volatile("mfence" : : : "memory");
}
