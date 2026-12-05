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
void *dma_alloc_low(unsigned long size, unsigned long align,
                    unsigned long long *phys);
void dma_high_enable(int on);
int dma_high_active(void);
void *minios_high_dma_alloc(unsigned long size, unsigned long align,
                            unsigned long long *phys);
struct minios_boot_info;
int dma_high_init(const struct minios_boot_info *bi);

#endif /* MINIOS_DMA_H */
