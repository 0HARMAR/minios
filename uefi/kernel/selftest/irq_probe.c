/*
 * irq_probe.c - IDT, Local APIC, LAPIC timer and 9560 MSI-X programming.
 *
 * MSI-X is programmed with vector 0x50 and the BSP's APIC ID.  The 9560 will
 * not raise a meaningful interrupt until firmware is loaded (M2), but the
 * table/control programming is read back and logged here.
 */
#include "irq_probe.h"
#include "apic.h"
#include "isr.h"
#include "log.h"
#include "mmio.h"
#include "pci.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define MSIX_VECTOR 0x50u
#define MSIX_CAP_ID 0x11u

static void irq_probe_msix(void)
{
    unsigned int bus;
    unsigned int dev;
    unsigned int func;
    u64 bar0;
    u64 bar_size;
    int bar_is64;
    volatile void *bar;
    int cap;
    u16 control;
    u32 table_reg;
    u32 pba_reg;
    u32 table_off;
    u32 pba_off;
    u32 id;
    volatile u32 *table;
    volatile u32 *pba;
    u16 command;

    if (!pci_find_9560_bdf(&bus, &dev, &func)) {
        klog("IRQ: no 9560 on bus 0; MSI-X test skipped\n");
        return;
    }
    if (!pci_lookup_9560(&bar0, &bar_size, &bar_is64)) {
        klog("IRQ: 9560 BAR0 lookup failed\n");
        return;
    }
    if (mmio_map(bar0, bar_size, &bar) != 0) {
        klog("IRQ: BAR0 map failed; MSI-X skipped\n");
        return;
    }

    cap = pci_find_cap(bus, dev, func, MSIX_CAP_ID);
    if (cap == 0) {
        klog("IRQ: 9560 has no MSI-X capability\n");
        return;
    }

    control = pci_config_read16(bus, dev, func, (unsigned int)cap + 2);
    table_reg = pci_config_read32(bus, dev, func, (unsigned int)cap + 4);
    pba_reg = pci_config_read32(bus, dev, func, (unsigned int)cap + 8);
    table_off = table_reg & ~7u;
    pba_off = pba_reg & ~7u;

    klog("IRQ: MSI-X cap@0x%x ctrl=0x%04x table(bir=%u off=0x%x) "
         "pba(bir=%u off=0x%x)\n",
         cap, control, table_reg & 7u, table_off, pba_reg & 7u, pba_off);

    if ((table_reg & 7u) != 0 || (pba_reg & 7u) != 0) {
        klog("IRQ: MSI-X table/PBA not in BAR0; skipped\n");
        return;
    }

    table = (volatile u32 *)((volatile u8 *)bar + table_off);
    pba = (volatile u32 *)((volatile u8 *)bar + pba_off);

    id = apic_id();
    table[0] = 0xFEE00000u | (id << 12);
    table[1] = 0;
    table[2] = MSIX_VECTOR;
    table[3] = 0; /* unmasked */
    mmio_barrier();

    command = pci_config_read16(bus, dev, func, 0x04);
    if ((command & 0x2u) == 0) {
        command |= 0x2u;
        pci_config_write16(bus, dev, func, 0x04, command);
    }

    control &= ~(1u << 14); /* clear function mask */
    control |= (1u << 15);  /* enable MSI-X */
    pci_config_write16(bus, dev, func, (unsigned int)cap + 2, control);
    mmio_barrier();

    control = pci_config_read16(bus, dev, func, (unsigned int)cap + 2);
    klog("IRQ: MSI-X table[0]=%08x %08x %08x %08x ctrl=0x%04x pba=%08x\n",
         table[0], table[1], table[2], table[3], control, pba[0]);
    klog("IRQ: MSI-X vector=0x%x apic_id=%u irq_count=%llu\n",
         MSIX_VECTOR, id, g_irq_counts[MSIX_VECTOR]);
}

void irq_probe(const struct minios_boot_info *bi)
{
    int hz;
    u64 start;
    u64 target;
    u64 guard;

    (void)bi;

    klog("IRQ: IDT + Local APIC + MSI-X\n");
    isr_init();
    klog("IRQ: IDT loaded, PIC masked\n");

    if (apic_init() != 0) {
        klog("IRQ: APIC init failed\n");
        return;
    }
    klog("IRQ: APIC id=%u base=0x%llx\n", apic_id(), apic_base());

    hz = apic_timer_start();
    klog("IRQ: timer %s (%d Hz)\n", hz != 0 ? "calibrated" : "fallback",
         hz);

    start = apic_timer_ticks();
    __asm__ volatile("sti" : : : "memory");
    target = start + 3;
    for (guard = 0; guard < 200000000ULL && apic_timer_ticks() < target;
         guard++)
        __asm__ volatile("pause");
    __asm__ volatile("cli" : : : "memory");

    klog("IRQ: timer self-test %s ticks=%llu\n",
         apic_timer_ticks() >= target ? "OK" : "TIMEOUT",
         apic_timer_ticks() - start);

    __asm__ volatile("int $0x51" : : : "memory");
    klog("IRQ: software int $0x51 count=%llu\n", g_irq_counts[0x51]);

    irq_probe_msix();
}
