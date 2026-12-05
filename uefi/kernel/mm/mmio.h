#ifndef MINIOS_MMIO_H
#define MINIOS_MMIO_H

/*
 * Map [phys, phys+size) as uncached (PCD) identity-mapped MMIO using 2 MiB
 * pages.  MMIO probe only needs one 1 GiB region per call; the target BAR0 is
 * 0x6013124000 (384 GiB), so the low-4-GiB identity map is not enough.
 * Returns 0 on success, negative on error.
 */
int mmio_map(unsigned long long phys, unsigned long long size,
             volatile void **virt);
int mmio_map_wb(unsigned long long phys, unsigned long long size,
                volatile void **virt);

unsigned int mmio_read32(volatile void *base, unsigned int offset);
void mmio_write32(volatile void *base, unsigned int offset,
                  unsigned int value);
void mmio_barrier(void);

#endif /* MINIOS_MMIO_H */
