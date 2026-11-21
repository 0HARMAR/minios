#ifndef MINIOS_PAGE_H
#define MINIOS_PAGE_H

#include "bootinfo.h"

/*
 * page allocator physical page allocator: a bitmap over the low 4 GiB.  Only
 * EfiConventionalMemory pages are freed; the kernel, loader, BootInfo,
 * firmware blob and memory map are explicitly reserved again so a quirky
 * firmware map cannot hand out live memory.
 */
int page_init(const struct minios_boot_info *bi);

/* Returns a physical address, or 0.  count/align_pages are in 4 KiB pages. */
unsigned long long page_alloc_pages(unsigned long count,
                                    unsigned long align_pages);
void page_free_pages(unsigned long long phys, unsigned long count);

unsigned long long page_free_count(void);

#endif /* MINIOS_PAGE_H */
