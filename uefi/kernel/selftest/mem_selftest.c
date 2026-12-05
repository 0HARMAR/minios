/*
 * mem_selftest.c - page/DMA allocator self-tests.
 *
 * Runs with interrupts disabled (the IRQ probe left them off): allocate, verify zero,
 * write/read, check alignment and free-count stability.
 */
#include "mem_selftest.h"
#include "dma.h"
#include "log.h"
#include "page.h"

typedef unsigned int u32;
typedef unsigned long long u64;

#define PAGE_SIZE 4096ULL

static int page_is_zero(u64 phys)
{
    const volatile u32 *p = (const volatile u32 *)(unsigned long)phys;
    unsigned int i;

    for (i = 0; i < PAGE_SIZE / 4; i++) {
        if (p[i] != 0)
            return 0;
    }
    return 1;
}

void mem_selftest(const struct minios_boot_info *bi)
{
    u64 free_before;
    u64 p;
    int zero;
    int ok;

    klog("MEM: page/DMA allocator\n");

    if (page_init(bi) != 0) {
        klog("MEM: page_init failed (no memory map)\n");
        return;
    }
    if (dma_high_init(bi) == 0)
        klog("MEM: high DMA window ready\n");
    else
        klog("MEM: high DMA window unavailable\n");

    free_before = page_free_count();
    klog("MEM: free pages=%llu (%llu MiB, below 4 GiB)\n",
         free_before, (free_before * PAGE_SIZE) >> 20);

    p = page_alloc_pages(1, 1);
    if (p == 0) {
        klog("MEM: 1-page alloc FAILED\n");
    } else {
        volatile u32 *q = (volatile u32 *)(unsigned long)p;

        zero = page_is_zero(p);
        q[0] = 0x4D314331u; /* "M1C1" */
        dma_barrier();
        ok = q[0] == 0x4D314331u;
        page_free_pages(p, 1);
        klog("MEM: 1 page phys=0x%llx zero=%s rw=%s\n", p,
             zero ? "OK" : "BAD", ok ? "OK" : "BAD");
    }

    p = page_alloc_pages(16, 16);
    if (p == 0) {
        klog("MEM: 16-page aligned alloc FAILED\n");
    } else {
        volatile u32 *q = (volatile u32 *)(unsigned long)p;
        int aligned = (p & (16ULL * PAGE_SIZE - 1)) == 0;

        q[0] = 0x4D314332u;
        q[16 * (PAGE_SIZE / 4) - 1] = 0x4D314333u;
        dma_barrier();
        ok = q[0] == 0x4D314332u &&
             q[16 * (PAGE_SIZE / 4) - 1] == 0x4D314333u;
        page_free_pages(p, 16);
        klog("MEM: 16 pages phys=0x%llx align=%s rw=%s\n", p,
             aligned ? "OK" : "BAD", ok ? "OK" : "BAD");
    }

    {
        u64 dp = 0;
        void *d = dma_alloc(64 * 1024, PAGE_SIZE, &dp);

        if (d == (void *)0) {
            klog("MEM: dma_alloc 64 KiB FAILED\n");
        } else {
            volatile u32 *q = (volatile u32 *)d;

            zero = page_is_zero(dp);
            q[0] = 0x4D314344u;
            q[(64 * 1024 / 4) - 1] = 0x4D314345u;
            dma_barrier();
            ok = q[0] == 0x4D314344u &&
                 q[(64 * 1024 / 4) - 1] == 0x4D314345u;
            dma_free(d, 64 * 1024);
            klog("MEM: dma 64 KiB phys=0x%llx zero=%s rw=%s\n", dp,
                 zero ? "OK" : "BAD", ok ? "OK" : "BAD");
        }
    }

    klog("MEM: free pages %llu -> %llu (%s)\n", free_before,
         page_free_count(),
         free_before == page_free_count() ? "stable" : "LEAK");
}
