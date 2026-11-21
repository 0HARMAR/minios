/*
 * page.c - M1c low-4-GiB physical page allocator.
 *
 * The bitmap covers physical pages 0..4 GiB (1,048,576 pages = 128 KiB).
 * Initial state is "used"; EfiConventionalMemory ranges are freed, then the
 * live kernel/loader/BootInfo/firmware/memory-map ranges are reserved again.
 * This is single-CPU and not preemptible, so no locks.
 */
#include "page.h"
#include "string.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;

#define PAGE_SIZE 4096ULL
#define LOW_4GIB 0x100000000ULL
#define MAX_PAGES (LOW_4GIB / PAGE_SIZE)
#define BITMAP_WORDS (MAX_PAGES / 64ULL)
#define LOW_1MIB 0x100000ULL

#define EFI_CONVENTIONAL_MEMORY 7u

struct efi_mem_desc {
    u32 type;
    u32 pad;
    u64 physical_start;
    u64 virtual_start;
    u64 page_count;
    u64 attributes;
};

static u64 g_bitmap[BITMAP_WORDS];
static u64 g_free_pages;

static int bit_test(u64 index)
{
    return (int)((g_bitmap[index / 64ULL] >> (index % 64ULL)) & 1ULL);
}

static void bit_set(u64 index)
{
    g_bitmap[index / 64ULL] |= 1ULL << (index % 64ULL);
}

static void bit_clear(u64 index)
{
    g_bitmap[index / 64ULL] &= ~(1ULL << (index % 64ULL));
}

static void page_reserve(u64 start, u64 size)
{
    u64 end;
    u64 page;

    if (size == 0)
        return;
    if (start > ~0ULL - size)
        return;
    end = start + size;
    if (start >= LOW_4GIB)
        return;
    if (end > LOW_4GIB)
        end = LOW_4GIB;

    start &= ~(PAGE_SIZE - 1);
    end = (end + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (end > LOW_4GIB)
        end = LOW_4GIB;

    for (page = start; page < end; page += PAGE_SIZE) {
        u64 index = page / PAGE_SIZE;

        if (!bit_test(index)) {
            bit_set(index);
            if (g_free_pages != 0)
                g_free_pages--;
        }
    }
}

static void page_free_range(u64 start, u64 end)
{
    u64 page;

    if (start >= LOW_4GIB)
        return;
    if (end > LOW_4GIB)
        end = LOW_4GIB;
    start = (start + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    end &= ~(PAGE_SIZE - 1);

    for (page = start; page < end; page += PAGE_SIZE) {
        u64 index = page / PAGE_SIZE;

        if (bit_test(index)) {
            bit_clear(index);
            g_free_pages++;
        }
    }
}

int page_init(const struct minios_boot_info *bi)
{
    const u8 *base;
    u64 count;
    u64 i;

    if (bi->memory_map == 0 || bi->memory_map_desc_size == 0)
        return -1;

    memset(g_bitmap, 0xFF, sizeof(g_bitmap));
    g_free_pages = 0;

    base = (const u8 *)(unsigned long)bi->memory_map;
    count = bi->memory_map_size / bi->memory_map_desc_size;

    for (i = 0; i < count; i++) {
        const struct efi_mem_desc *d =
            (const struct efi_mem_desc *)(base + i * bi->memory_map_desc_size);
        u64 start;
        u64 bytes;
        u64 end;

        if (d->type != EFI_CONVENTIONAL_MEMORY)
            continue;
        if (d->page_count > (~0ULL - d->physical_start) / PAGE_SIZE)
            continue;

        start = d->physical_start;
        bytes = d->page_count * PAGE_SIZE;
        end = start + bytes;

        /* Keep the first MiB (IVT/BDA/legacy holes) out of the pool. */
        if (start < LOW_1MIB)
            start = LOW_1MIB;
        if (start >= LOW_4GIB)
            continue;
        if (end <= start)
            continue;
        page_free_range(start, end);
    }

    /* Trust nothing: reserve everything the running kernel depends on. */
    page_reserve(bi->kernel_base, bi->kernel_size);
    page_reserve(bi->loader_base, bi->loader_size);
    page_reserve((u64)(unsigned long)bi, sizeof(*bi));
    if (bi->fw_base != 0 && bi->fw_size != 0)
        page_reserve(bi->fw_base, bi->fw_size);
    if (bi->memory_map != 0 && bi->memory_map_size != 0)
        page_reserve(bi->memory_map, bi->memory_map_size);

    return 0;
}

unsigned long long page_alloc_pages(unsigned long count,
                                    unsigned long align_pages)
{
    unsigned long align;
    u64 start;

    if (count == 0 || (u64)count > g_free_pages)
        return 0;

    align = align_pages != 0 ? align_pages : 1;
    {
        unsigned long p = 1;

        while (p < align)
            p <<= 1;
        align = p;
    }

    start = 0;
    while (start + count <= MAX_PAGES) {
        unsigned long i;
        int free_run = 1;

        start = (start + align - 1) & ~((u64)align - 1);
        if (start + count > MAX_PAGES)
            break;

        for (i = 0; i < count; i++) {
            if (bit_test(start + i)) {
                free_run = 0;
                break;
            }
        }

        if (free_run) {
            u64 phys;

            for (i = 0; i < count; i++)
                bit_set(start + i);
            g_free_pages -= count;

            phys = start * PAGE_SIZE;
            memset((void *)(unsigned long)phys, 0, (u64)count * PAGE_SIZE);
            return phys;
        }
        start++;
    }
    return 0;
}

void page_free_pages(unsigned long long phys, unsigned long count)
{
    u64 start;
    unsigned long i;

    if (phys == 0 || count == 0)
        return;
    if ((phys & (PAGE_SIZE - 1)) != 0)
        return;

    start = phys / PAGE_SIZE;
    if (start + count > MAX_PAGES)
        return;

    for (i = 0; i < count; i++) {
        if (bit_test(start + i)) {
            bit_clear(start + i);
            g_free_pages++;
        }
    }
}

unsigned long long page_free_count(void)
{
    return g_free_pages;
}
