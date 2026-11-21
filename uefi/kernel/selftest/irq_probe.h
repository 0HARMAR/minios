#ifndef MINIOS_IRQ_PROBE_H
#define MINIOS_IRQ_PROBE_H

#include "bootinfo.h"

/* IDT, Local APIC, LAPIC timer and 9560 MSI-X programming. */
void irq_probe(const struct minios_boot_info *bi);

#endif /* MINIOS_IRQ_PROBE_H */
