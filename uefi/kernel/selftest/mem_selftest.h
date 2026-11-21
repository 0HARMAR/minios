#ifndef MINIOS_MEM_SELFTEST_H
#define MINIOS_MEM_SELFTEST_H

#include "bootinfo.h"

/* Physical page allocator, DMA allocator and self-tests. */
void mem_selftest(const struct minios_boot_info *bi);

#endif /* MINIOS_MEM_SELFTEST_H */
