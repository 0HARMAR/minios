/*
 * mmio_probe.c - reach the 9560 BAR0 above 4 GiB and read CSRs.
 *
 * BAR0 is a 64-bit non-prefetchable 16 KiB window at 0x6013124000 on the
 * target.  This module maps the containing 1 GiB region as uncached, reads
 * a few known 9000-series CSRs and the first MSI-X table entry, and runs a
 * high-RAM mapping self-test so QEMU (no 9560) can validate the page-table
 * code too.
 *
 * It is read-only: no device reset, no firmware, no interrupt programming.
 */
#include "mmio_probe.h"
#include "pci.h"
#include "mmio.h"
#include "log.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;

#define LOW_4GIB 0x100000000ULL
#define ONE_GIB 0x40000000ULL
#define TWO_MIB 0x200000ULL

#define CSR_HW_IF_CONFIG_REG 0x000u
#define CSR_GP_CNTRL 0x024u
#define CSR_HW_REV 0x028u
#define MSIX_TABLE_OFF 0x2000u

struct efi_mem_desc {
    u32 type;
    u32 pad;
    u64 physical_start;
    u64 virtual_start;
    u64 page_count;
    u64 attributes;
};

#define EFI_CONVENTIONAL_MEMORY 7u

static int find_high_ram(const struct minios_boot_info *bi, u64 *out)
{
    const u8 *base;
    u64 count;
    u64 i;

    if (bi->memory_map == 0 || bi->memory_map_desc_size == 0)
        return 0;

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
        if (d->page_count > (~0ULL - d->physical_start) / 4096ULL)
            continue;

        start = d->physical_start;
        bytes = d->page_count * 4096ULL;
        end = start + bytes;
        if (end <= LOW_4GIB)
            continue;
        if (start < LOW_4GIB)
            start = LOW_4GIB;

        start = (start + (TWO_MIB - 1)) & ~(TWO_MIB - 1);
        if (start + TWO_MIB <= end) {
            *out = start;
            return 1;
        }
    }
    return 0;
}

void mmio_probe(const struct minios_boot_info *bi)
{
    u64 bar0 = 0;
    u64 bar_size = 0;
    int bar_is64 = 0;

    klog("MMIO: 9560 BAR probe\n");

    if (pci_lookup_9560(&bar0, &bar_size, &bar_is64)) {
        volatile void *bar = (volatile void *)0;
        int rc;

        klog("MMIO: BAR0 %s addr=0x%llx size=%llu\n",
             bar_is64 ? "64-bit" : "32-bit", bar0, bar_size);

        if (bar_size == 0) {
            klog("MMIO: BAR0 size unknown; skipping map\n");
        } else {
            rc = mmio_map(bar0, bar_size, &bar);
            if (rc == 0) {
                u32 hw_if;
                u32 gp;
                u32 rev;

                klog("MMIO: mapped region 0x%llx-0x%llx (PCD 2MiB pages)\n",
                     bar0 & ~(ONE_GIB - 1),
                     (bar0 & ~(ONE_GIB - 1)) + ONE_GIB);

                hw_if = mmio_read32(bar, CSR_HW_IF_CONFIG_REG);
                gp = mmio_read32(bar, CSR_GP_CNTRL);
                rev = mmio_read32(bar, CSR_HW_REV);

                klog("MMIO: CSR_HW_IF_CONFIG_REG=0x%08x\n", hw_if);
                klog("MMIO: CSR_GP_CNTRL       =0x%08x\n", gp);
                klog("MMIO: CSR_HW_REV         =0x%08x\n", rev);

                if (hw_if == 0xFFFFFFFFu && gp == 0xFFFFFFFFu &&
                    rev == 0xFFFFFFFFu)
                    klog("MMIO: BAR reads all ones (device D3?); "
                         "mapping itself is OK\n");

                klog("MMIO: MSI-X table[0]=%08x %08x %08x %08x\n",
                     mmio_read32(bar, MSIX_TABLE_OFF + 0),
                     mmio_read32(bar, MSIX_TABLE_OFF + 4),
                     mmio_read32(bar, MSIX_TABLE_OFF + 8),
                     mmio_read32(bar, MSIX_TABLE_OFF + 12));
            } else {
                klog("MMIO: BAR map failed rc=%d\n", rc);
            }
        }
    } else {
        klog("MMIO: 9560 not found on bus 0\n");
    }

    {
        u64 ram = 0;

        if (!find_high_ram(bi, &ram)) {
            klog("MMIO: no conventional RAM above 4 GiB; map test skipped\n");
        } else {
            volatile void *p = (volatile void *)0;
            int rc = mmio_map(ram, TWO_MIB, &p);

            if (rc == 0) {
                volatile u32 *q = (volatile u32 *)p;
                u32 old = q[0];
                u32 got;

                q[0] = 0x4D314130u; /* "M1A0" */
                mmio_barrier();
                got = q[0];
                q[0] = old;
                mmio_barrier();

                klog("MMIO: high RAM @0x%llx write/read %s (0x%08x)\n",
                     ram, got == 0x4D314130u ? "OK" : "BAD", got);
            } else {
                klog("MMIO: high RAM map failed rc=%d\n", rc);
            }
        }
    }
}
