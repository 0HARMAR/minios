#ifndef MINIOS_DMA_H
#define MINIOS_DMA_H

/*
 * DMA allocator DMA allocator.  Buffers are physically contiguous, below 4 GiB,
 * zeroed, and aligned to at least the requested alignment.  The CPU pointer
 * equals the physical address (low-4-GiB identity map).
 */
void *dma_alloc(unsigned long size, unsigned long align,
                unsigned long long *phys);
void dma_free(void *virt, unsigned long size);
void dma_barrier(void);

#endif /* MINIOS_DMA_H */
