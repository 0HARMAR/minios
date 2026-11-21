/*
 * iwl_trans.c - minimal PCIe transport for the 9560 (M2b).
 *
 * This is intentionally small: find the device, enable memory/bus-master,
 * map BAR0 through the existing PCD mapper and provide CSR read/write/poll
 * helpers.  Ownership and APM live in iwl_apm.c.
 */
#include "iwl_trans.h"
#include "iwl_csr.h"
#include "pci.h"
#include "mmio.h"
#include "delay.h"
#include "log.h"

#define PCI_COMMAND_REG 0x04u
#define PCI_COMMAND_MEMORY 0x0002u

iwl_u32 iwl_read32(const struct iwl_dev *d, iwl_u32 offset)
{
    return mmio_read32(d->mmio, offset);
}

void iwl_write32(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 value)
{
    mmio_write32(d->mmio, offset, value);
    mmio_barrier();
}

void iwl_set_bits(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 bits)
{
    iwl_u32 value = iwl_read32(d, offset);

    iwl_write32(d, offset, value | bits);
}

void iwl_clear_bits(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 bits)
{
    iwl_u32 value = iwl_read32(d, offset);

    iwl_write32(d, offset, value & ~bits);
}

int iwl_poll_bits_mask(const struct iwl_dev *d, iwl_u32 offset,
                       iwl_u32 bits, iwl_u32 mask, unsigned int timeout_us,
                       iwl_u32 *last)
{
    unsigned int t = 0;

    for (;;) {
        iwl_u32 value = iwl_read32(d, offset);

        if (last != (iwl_u32 *)0)
            *last = value;
        if ((value & mask) == (bits & mask))
            return 0;
        if (t >= timeout_us)
            break;
        delay_us(10);
        t += 10;
    }
    return -1;
}

int iwl_dev_open(struct iwl_dev *d)
{
    unsigned int bus;
    unsigned int dev;
    unsigned int func;
    iwl_u64 bar0;
    iwl_u64 bar_size;
    int bar_is64;
    unsigned int command;
    unsigned long long map_size;
    int rc;

    if (d == (struct iwl_dev *)0)
        return -1;

    d->mmio = (volatile void *)0;
    d->bar0 = 0;
    d->bar0_size = 0;
    d->hw_rev = 0;

    if (!pci_find_9560_bdf(&bus, &dev, &func))
        return -2;

    if (!pci_lookup_9560(&bar0, &bar_size, &bar_is64))
        return -2;

    (void)bar_is64;

    if (bar_size == 0)
        return -3;

    d->bus = bus;
    d->dev = dev;
    d->func = func;
    d->bar0 = bar0;
    d->bar0_size = bar_size;

    command = pci_config_read16(bus, dev, func, PCI_COMMAND_REG);
    d->pci_cmd_old = command;
    /* Bus mastering is deferred to M2c: no DMA is started in M2b. */
    command |= PCI_COMMAND_MEMORY;
    pci_config_write16(bus, dev, func, PCI_COMMAND_REG,
                       (unsigned short)command);
    d->pci_cmd_new = pci_config_read16(bus, dev, func, PCI_COMMAND_REG);

    map_size = bar_size;
    if (map_size < 4096ULL)
        map_size = 4096ULL;

    rc = mmio_map(bar0, map_size, &d->mmio);
    if (rc != 0)
        return -4;

    d->hw_rev = iwl_read32(d, IWL_CSR_HW_REV);
    if (d->hw_rev == 0xFFFFFFFFu)
        return -5;

    return 0;
}
